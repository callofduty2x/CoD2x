#ifndef ASM_CALL_H
#define ASM_CALL_H

/*
====================================================================================================================
Call of an original engine function, written at the place of the call
====================================================================================================================

    call(address, arguments...);                // no return value
    call<ReturnType>(address, arguments...);

Why it exists:
    The engine functions are not normal C functions. The original compiler passed many parameters in registers it
    chose itself (eax, edx, esi, ...), different for every function, so they can not be called through a C function
    pointer. Binary Ninja shows where each parameter is:

        004c2860    float* CG_FadeColor(int32_t startMsec @ edx, int32_t totalMsec @ ecx, int32_t fadeMsec)
                                                          ^ in edx              ^ in ecx          ^ on the stack

    which is written as:

        float* color = call<float*>(0x004c2860, edx(startMsec), ecx(totalMsec), fadeMsec);

How to write the arguments:
    eax(value) ... edi(value)   the parameter is passed in that register
    value  or  push(value)      the parameter is passed on the stack
    WL(eax, push)(value)        register on Windows, stack on Linux (the Linux functions take everything on the stack)
    a parameter of a hook       (esi<int> time, asm_hook.h) goes back to the place it came from: call(address, time)

    - The arguments are written in the order of the prototype in Binary Ninja.
    - The value can be any expression: eax(ent->client), eax(5), "text".
    - A struct is passed on the stack by value, an array as a pointer to it.
    - Integers smaller than 32 bits (char, bool, short) are extended to 32 bits.

How to write the return type:
    call(...)                   nothing is returned (the same as call<void>(...))
    call<int>(...)              integer / pointer / enum, read from eax
    call<bool>(...)             read from al only (the engine does not set the rest of eax)
    call<float>(...)            float / double, read from the FPU register st0

What is checked by the compiler:
    - two parameters in the same register, a parameter that does not fit a register
    - double / 64 bit integer parameters (the engine does not have them), types that can not be copied as bytes
    - a return type that does not fit eax

What is NOT checked - it must match Binary Ninja:
    - the address, the registers, the order and the number of the stack parameters, the return type
    - float parameters: the value must be a float (1.0f), an int (1) would be passed as the integer 1

What the call does, step by step (example CG_FadeColor above):
    1. the register values are written into an array:   regs  = { eax: 0, ebx: 0, ecx: totalMsec, edx: startMsec, esi: 0, edi: 0 }
    2. the stack values are written into an array:      stack = { fadeMsec }
    3. one block of assembly (ASM_CALL_CODE) pushes the stack values, loads the registers, calls the function and
       cleans the stack
    4. the result is read from eax / al / st0 and converted to ReturnType

    Steps 1, 2 and 4 are normal C++ and the compiler is free to optimize them. Step 3 is ONE assembly statement,
    so the compiler can not put its own code between loading the registers and the call. That is the difference
    to assembly written as several statements, which breaks when the compiler puts its code between them.
*/

#include <stdint.h>
#include <string.h>
#include <type_traits>

// Everything in this file is always put directly into the calling function, also with -O0 and -fno-inline.
// A call of an engine function is then a few instructions of the function that makes it, and a crash report shows
// that function instead of a helper of this file.
#define ASM_CALL_INLINE inline __attribute__((always_inline))



// ====================================================================================================================
// Arguments: eax(value), ..., edi(value), push(value)
// ====================================================================================================================

// The registers a parameter can be passed in. The value is the index into the array of the register values,
// the assembly code (ASM_CALL_CODE) reads the array in this order.
enum asm_call_reg {
    ASM_CALL_REG_EAX,
    ASM_CALL_REG_EBX,
    ASM_CALL_REG_ECX,
    ASM_CALL_REG_EDX,
    ASM_CALL_REG_ESI,
    ASM_CALL_REG_EDI,
    ASM_CALL_REG_COUNT,
    // Only a parameter of a hook (ebp<T>, asm_hook.h): the place of the engine's ebp in the frame of its entry.
    // It can not be passed to a call, ebp is the stack frame of our function.
    ASM_CALL_REG_EBP = ASM_CALL_REG_COUNT
};

// The type of a value without the register: asm_call_valueType<esi<int>> is int, asm_call_valueType<int> is int
template<typename A, typename = void> struct asm_call_value { typedef A type; };
template<typename A> struct asm_call_value<A, std::void_t<typename A::asm_call_type>> { typedef typename A::asm_call_type type; };
template<typename A> using asm_call_valueType = typename asm_call_value<A>::type;

// A value together with the register it is passed in: eax<T>, ..., edi<T>. The register is a part of the type, so the
// compiler knows where each value goes and nothing is decided when the game runs. It is used in two places:
//   call(0x0040f850, esi(time));           a call of an engine function: the value goes out in esi
//                                          (esi(time) makes an esi<int>, it does not touch the register yet)
//   void hook_CL_Frame(esi<int> time)      a hook (asm_hook.h): the value arrives in esi
// In the code of a hook it is used like the value itself (time + 1, font->pixelHeight, ent = NULL).
// (ASM_CALL_PLACE makes one such type. index = its asm_call_reg, -1 for the stack: push<T> below.)
#define ASM_CALL_PLACE(name, index) \
    /* (may_alias: a hook reads the saved register through this type, asm_hook.h) */ \
    template<typename T> struct __attribute__((may_alias)) name { \
        typedef T asm_call_type; \
        static constexpr int asm_call_reg = index; \
        T value; \
        ASM_CALL_INLINE name(T v) : value(v) {} \
        ASM_CALL_INLINE operator T&() { return value; } \
        ASM_CALL_INLINE operator const T&() const { return value; } \
        ASM_CALL_INLINE T operator->() const { return value; } \
        ASM_CALL_INLINE name& operator=(T v) { value = v; return *this; } \
    }; \
    /* esi(value) of a value that already has a register (a parameter of a hook) takes only the value */ \
    template<typename T> name(T) -> name<asm_call_valueType<T>>;

ASM_CALL_PLACE(eax, ASM_CALL_REG_EAX)
ASM_CALL_PLACE(ebx, ASM_CALL_REG_EBX)
ASM_CALL_PLACE(ecx, ASM_CALL_REG_ECX)
ASM_CALL_PLACE(edx, ASM_CALL_REG_EDX)
ASM_CALL_PLACE(esi, ASM_CALL_REG_ESI)
ASM_CALL_PLACE(edi, ASM_CALL_REG_EDI)

// ebp<T>: only a parameter of a hook - a value the engine function keeps in ebp at the place of the hooked call
//   void dvar_print_setVariantMessage(esi<dvar_t*> dvar, ebp<int> source, int channel, const char* msg)
ASM_CALL_PLACE(ebp, ASM_CALL_REG_EBP)

// push<T>: a value on the stack, written the same way as a register. The same as the value alone, it only says
// where the value is. It is needed where the place differs between the platforms:
//   call(address, WL(eax, push)(value));               register on Windows, stack on Linux
//   int SV_Function(WL(esi, push)<client_t*> cl)       a hook of both platforms with one definition (asm_hook.h)
ASM_CALL_PLACE(push, -1)

// True for eax<T>, ..., edi<T> and push<T>, false for a plain value
template<typename A> constexpr bool asm_call_hasPlace = !std::is_same<asm_call_valueType<A>, A>::value;

// The value of an argument without its place
template<typename A> ASM_CALL_INLINE const asm_call_valueType<A>& asm_call_valueOf(const A& arg) {
    if constexpr (asm_call_hasPlace<A>)
        return arg.value;
    else
        return arg;
}



// ====================================================================================================================
// Where an argument goes and how big it is (known when compiling)
// ====================================================================================================================

// A stack argument: no register, takes 1 value of 32 bits (int, float, pointer) or more (a struct)
template<typename A, typename = void> struct asm_call_argInfo {
    static constexpr int reg = -1;
    static constexpr uint32_t stackWords = (sizeof(A) + 3) / 4; // size in bytes rounded up to 32 bit values
};

// An argument with its place: eax(value), ... in a register, push(value) on the stack
template<typename A> struct asm_call_argInfo<A, std::void_t<typename A::asm_call_type>> {
    static constexpr int reg = A::asm_call_reg;
    static constexpr uint32_t stackWords = A::asm_call_reg >= 0 ? 0 : (sizeof(typename A::asm_call_type) + 3) / 4;
};

// False when two arguments use the same register: call(address, eax(a), eax(b))
template<typename... A> constexpr bool asm_call_hasUniqueRegs() {
    int regs[] = { -1, asm_call_argInfo<A>::reg... }; // the -1 only keeps the array from being empty
    int used = 0; // bit for each register seen
    for (int reg : regs) {
        if (reg < 0)
            continue; // stack argument
        if (used & (1 << reg))
            return false;
        used |= 1 << reg;
    }
    return true;
}



// ====================================================================================================================
// Writing the arguments into the two arrays (register values, stack values)
// ====================================================================================================================

// Writes one value as 32 bit values, the way the engine reads it from a register or from the stack
template<typename T> ASM_CALL_INLINE void asm_call_store(const T& value, uint32_t* words) {
    static_assert(std::is_trivially_copyable<T>::value, "only simple types can be passed to the engine");
    static_assert(!std::is_arithmetic<T>::value || sizeof(T) <= 4, "the engine takes float and 32 bit integers, not double / 64 bit");

    if constexpr (std::is_null_pointer<T>::value) {
        // nullptr has its own type without a value to copy
        words[0] = 0;
    } else if constexpr (std::is_integral<T>::value && sizeof(T) < 4) {
        // char / bool / short: extended to 32 bits with its sign, the engine may read the whole register / stack value
        words[0] = (uint32_t)(int32_t)value;
    } else {
        // int, float, pointer, enum, struct: the bytes are copied as they are (a float is not converted to an integer)
        words[(sizeof(T) - 1) / 4] = 0; // zero the last 32 bit value first, a struct may not fill it whole
        memcpy(words, &value, sizeof(T));
    }
}

// Puts one argument into the array of the register values or behind the stack values written so far
template<typename A> ASM_CALL_INLINE void asm_call_addArgument(const A& arg, uint32_t* regs, uint32_t* stack, uint32_t& stackCount) {
    (void)regs; (void)stack; (void)stackCount; // each argument uses only one of the two arrays (against a warning of older compilers)
    if constexpr (asm_call_argInfo<A>::reg >= 0) {
        // Register argument: written to the place of its register
        static_assert(sizeof(asm_call_valueType<A>) <= 4, "parameter does not fit a register");
        static_assert(asm_call_argInfo<A>::reg < ASM_CALL_REG_COUNT, "ebp can not be passed to a call, only read by a hook: pass its value (source.value) or push(source)");
        asm_call_store(arg.value, &regs[asm_call_argInfo<A>::reg]);
    } else {
        // Stack argument
        asm_call_store(asm_call_valueOf(arg), stack + stackCount);
        stackCount += asm_call_argInfo<A>::stackWords;
    }
}



// ====================================================================================================================
// The assembly: pushes the stack values, loads the registers, calls the function, cleans the stack
// ====================================================================================================================

/*
When the block starts (set by the compiler, see the operands in asm_call_runInt):
    eax = address of the engine function
    ecx = number of the stack values
    edx = array of the stack values, in the order of the prototype
    esi = array of the 6 register values, in the order of asm_call_reg

The stack when the engine function runs (higher addresses on the top):

    [ebp+4]   address of the label 1    <- "call 1f"; looks like a return address into our function
    [ebp]     ebp of our function       <- "push ebp"; together they are a normal stack frame, so a stack trace
                                           from inside the engine function continues into our code
    [ebp-4]   address of the engine function (the registers are all needed for the parameters)
              last stack parameter
              ...
              first stack parameter
    [esp]     return address behind "call *-4(%ebp)"

After the call esp is restored from ebp. Some engine functions remove their stack parameters themselves (ret N),
some leave them to the caller (ret) - this way both work and we do not have to know which one it is.
*/
#define ASM_CALL_CODE \
    /* stack frame */ \
    "call 1f\n"                         /* push the address of the next instruction as a fake return address */ \
    "1: push %%ebp\n"                   /* save ebp of our function */ \
    "mov %%esp, %%ebp\n"                /* ebp = this frame, it does not change until the end */ \
    "push %%eax\n"                      /* keep the function address at [ebp-4], eax is needed for a parameter */ \
    /* stack parameters, the last one first, so the first one ends at the lowest address */ \
    "2: test %%ecx, %%ecx\n"            /* while (ecx != 0) */ \
    "jz 3f\n" \
    "pushl -4(%%edx,%%ecx,4)\n"         /*     push stack[ecx - 1] */ \
    "dec %%ecx\n"                       /*     ecx-- */ \
    "jmp 2b\n" \
    /* register parameters, a register without a parameter gets 0 */ \
    "3: mov 0(%%esi), %%eax\n"          /* eax = regs[ASM_CALL_REG_EAX] */ \
    "mov 4(%%esi), %%ebx\n"             /* ebx = regs[ASM_CALL_REG_EBX] */ \
    "mov 8(%%esi), %%ecx\n"             /* ecx = regs[ASM_CALL_REG_ECX] */ \
    "mov 12(%%esi), %%edx\n"            /* edx = regs[ASM_CALL_REG_EDX] */ \
    "mov 20(%%esi), %%edi\n"            /* edi = regs[ASM_CALL_REG_EDI] */ \
    "mov 16(%%esi), %%esi\n"            /* esi = regs[ASM_CALL_REG_ESI], the last one: esi was the array itself */ \
    /* the call */ \
    "call *-4(%%ebp)\n"                 /* call the engine function */ \
    /* cleaning */ \
    "mov %%ebp, %%esp\n"                /* remove the stack parameters and the function address */ \
    "pop %%ebp\n"                       /* ebp of our function again */ \
    "add $4, %%esp\n"                   /* remove the fake return address */

// What the engine function may change besides the registers given as operands - the compiler does not keep
// anything in them over the call. (eax, ecx, edx, esi are operands, they are marked as changed there.)
#define ASM_CALL_CLOBBERS \
    "ebx", "edi", \
    "memory",       /* the function reads and writes memory, so our variables must be stored before the call */ \
    "cc",           /* the flags */ \
    "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)", \
    "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"

// Operands of the assembly: "a" = eax, "c" = ecx, "d" = edx, "S" = esi, "t" = st0 (top of the FPU stack).
// "+" means the register is read and also changed by the block, "=" only written.

// Runs the call and returns eax (for functions that return an integer, a pointer or nothing)
ASM_CALL_INLINE uint32_t asm_call_runInt(uint32_t func, const uint32_t* regs, const uint32_t* stack, uint32_t stackCount) {
    __asm__ volatile(ASM_CALL_CODE
        : "+a"(func), "+c"(stackCount), "+d"(stack), "+S"(regs)
        :
        : "st", ASM_CALL_CLOBBERS);
    return func; // eax after the call
}

// Runs the call and returns st0 (for functions that return a float or a double).
// A separate function, because the compiler has to know if a value is left on the FPU stack: calling a float
// function with asm_call_runInt (or the other way) would break the FPU stack.
ASM_CALL_INLINE long double asm_call_runFloat(uint32_t func, const uint32_t* regs, const uint32_t* stack, uint32_t stackCount) {
    long double ret;
    __asm__ volatile(ASM_CALL_CODE
        : "=t"(ret), "+a"(func), "+c"(stackCount), "+d"(stack), "+S"(regs)
        :
        : ASM_CALL_CLOBBERS);
    return ret;
}



// ====================================================================================================================
// call(address, arguments...)  /  call<ReturnType>(address, arguments...)
// ====================================================================================================================

// R = return type (void when not given), A = types of the arguments (found by the compiler from the call)
// (A&& = each argument is taken as it is written, std::decay_t<A> = its type as a value: an array is a pointer)
template<typename R = void, typename... A> ASM_CALL_INLINE R call(uint32_t address, A&&... args) {
    static_assert(asm_call_hasUniqueRegs<std::decay_t<A>...>(), "two parameters in the same register");

    // The two arrays for the assembly
    uint32_t regs[ASM_CALL_REG_COUNT] = {};                         // a register without a parameter is 0
    uint32_t stack[(asm_call_argInfo<std::decay_t<A>>::stackWords + ... + 1)]; // sum of the sizes of the stack arguments (+ 1, an array can not be empty)
    uint32_t stackCount = 0;
    stack[0] = 0; // not read when there is no stack parameter, set only against a compiler warning

    // For each argument, in the order they are written: put it into regs or behind the last value of stack
    (asm_call_addArgument<std::decay_t<A>>(args, regs, stack, stackCount), ...);

    // Run it and read the result the way the return type is returned
    if constexpr (std::is_floating_point<R>::value) {
        return (R)asm_call_runFloat(address, regs, stack, stackCount);
    } else if constexpr (std::is_void<R>::value) {
        asm_call_runInt(address, regs, stack, stackCount);
    } else {
        static_assert(std::is_integral<R>::value || std::is_enum<R>::value || std::is_pointer<R>::value, "return type must be void, an integer, an enum, a pointer or a float");
        static_assert(sizeof(R) <= 4, "return type does not fit eax");
        uint32_t result = asm_call_runInt(address, regs, stack, stackCount);
        if constexpr (std::is_same<R, bool>::value)
            return (uint8_t)result != 0; // a bool is returned in al, the rest of eax is not set
        else
            return (R)result;
    }
}

#endif
