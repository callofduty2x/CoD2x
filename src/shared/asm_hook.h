#ifndef ASM_HOOK_H
#define ASM_HOOK_H

/*
====================================================================================================================
Hook: our function called by the engine instead of an original engine function
====================================================================================================================

    patch_call<hook_CL_Frame>(0x0043506a);

Why it exists:
    The engine passes many parameters in registers (see asm_call.h). A C function does not know that a register
    holds a parameter, so the compiler is free to use that register before the code of the hook reads it. Reading
    the register by assembly on the first line of the hook works only as long as the compiler does not do so -
    nothing ensures it.

    Here the registers are saved by a few fixed instructions (the "entry" of the hook) before any compiled code
    runs, and the hook gets them as normal parameters.

How to write a hook:
    The parameters are written like the prototype in Binary Ninja, a parameter in a register has the register as
    its type:

        005322c0    int32_t UI_DrawText(char* text, int32_t len, void* font @ esi, float x, float y,
                        enum horizontalAlign_e horzAlign @ edi, enum verticalAlign_e vertAlign @ ebx, float scale, ...)

        static void editfield_drawValue(const char* text, int len, esi<fontHandle_t*> font, float x, float y,
                        edi<int32_t> horzAlign, ebx<int32_t> vertAlign, float scale, float* color, int32_t style)
        {
            ...
            call(0x005322c0, text, len, font, x, y, horzAlign, vertAlign, scale, color, style);
        }

        patch_call<editfield_drawValue>(0x0053fdd0);        also patch_jump<function>(address)

    - The stack parameters are in the order of the prototype, a register parameter can be anywhere between them.
    - A parameter passed on to call() goes back to the place it came from (font to esi). To put it elsewhere:
      edi(font), push(font).
    - A function hooked in the Windows and the Linux game has one definition, each parameter says where it is
      in both: WL(edi, push)<char*> iwd is in edi on Windows and on the stack on Linux. When the two games push
      the stack parameters in another order, it is two functions.
    - Our own code calls the hook like any function: FS_iwIwd(name, "main").
    - esi<T> is used like a T: font->pixelHeight, horzAlign == 0, font = NULL. Where the compiler can not tell
      (printf("%i", time)), write time.value.
    - A register smaller than 32 bits (bool @ al, char @ cl) is written as eax<bool>, ecx<char>: only its low
      bits are read.
    - ebp<T> is a value the engine function keeps in ebp at the hooked call (one of its own parameters or locals,
      seen in the disassembly around the call). It can be read by a hook, not passed to call().
    - A struct is taken from the stack by value (netaddr_s), like the engine passes it.
    - The return value is returned the normal way (eax, al, st0).
    - esi<int>& (a reference) can be written to: the register has the new value when the hook returns.
    - patch_call<function, 8>(address) for a hook of a function that removes 8 bytes of its stack parameters
      itself (ret 8).
    - hook<function>() is the address the engine has to call, for the places that are not a call or a jump
      (a table of functions, a pushed address).

What the engine sees:
    eax         the return value of the hook. A void hook leaves in it what its last call left there, like a C function.
    ebx, ecx, edx, esi, edi     the same values as before the call (or the ones written through a reference).
                The original functions often do not change ecx / edx and the compiler of the game counted on it,
                while a C function is free to change them. With the entry it can not happen.

What is checked by the compiler:
    - two parameters in the same register, a parameter that does not fit a register, a return type that does
      not fit eax, parameter types that can not be copied as bytes

What is NOT checked - it must match Binary Ninja:
    - the registers, the order and the number of the stack parameters

How it works:
    hook<function>() returns the address of the entry of that function. The entry (asm_hook_entry) is made by the
    compiler once for every hook, all with the same instructions:

        push ebp                    a normal stack frame, a stack trace goes through it to the engine
        mov  ebp, esp
        push edi, esi, edx, ecx, ebx, eax       the registers, in the order of asm_call_reg from the lowest address
        push esp                    address of the saved registers = the parameter of asm_hook_run
        call asm_hook_run           reads the parameters and calls the hook (normal C++)
        add  esp, 8                 removes that parameter and the saved eax, eax keeps the return value
        pop  ebx, ecx, edx, esi, edi, ebp
        ret

    The stack inside asm_hook_run, from the address it gets ("frame"):

        frame[0..5]     eax, ebx, ecx, edx, esi, edi when the engine called
        frame[6]        ebp of the engine (ebp<T>, ASM_CALL_REG_EBP)
        frame[7]       return address into the engine
        frame[8...]     the stack parameters of the engine, the first one first

    Linux has no entry: the functions of that game take everything on the stack, so the engine calls the hook
    itself (push<T> is passed exactly like a T). A hook with a register parameter there does not compile.
====================================================================================================================
*/

#include "asm_call.h"

#include <utility>

#include "patch.h"

#define ASM_HOOK_FRAME_STACK 8  // index of the first stack parameter in the frame, see above


// Reads one parameter of the hook from the frame.
// A = type of the parameter, stackIndex = number of the 32 bit stack values before it
template<typename A> ASM_CALL_INLINE A asm_hook_load(uint32_t* frame, uint32_t stackIndex) {
    if constexpr (std::is_lvalue_reference<A>::value) {
        // esi<int>&: the saved register itself, the entry loads the register from it when the hook returns
        typedef std::remove_reference_t<A> Arg;
        static_assert(asm_call_argInfo<Arg>::reg >= 0, "only a parameter in a register can be a reference");
        static_assert(sizeof(Arg) == 4, "a register taken by reference must have 32 bits");
        return *(Arg*)&frame[asm_call_argInfo<Arg>::reg]; // (allowed by may_alias of the register types)
    } else {
        typedef asm_call_valueType<A> T;
        static_assert(std::is_trivially_copyable<T>::value, "only simple types can be taken from the engine");
        static_assert(asm_call_argInfo<A>::reg < 0 || sizeof(T) <= 4, "parameter does not fit a register");

        // The bytes are copied as they are. A type smaller than 32 bits takes the low bytes, the rest is not set by the engine.
        const uint32_t* source = asm_call_argInfo<A>::reg >= 0 ? &frame[asm_call_argInfo<A>::reg] : &frame[ASM_HOOK_FRAME_STACK + stackIndex];
        if constexpr (std::is_same<T, bool>::value) {
            return A((uint8_t)*source != 0); // only 0 and 1 are a valid bool
        } else {
            T value;
            memcpy(&value, source, sizeof(T));
            return A(value);
        }
    }
}

// Number of the 32 bit stack values before the parameter with the index: the sum of the sizes of the stack parameters before it
template<typename... A> constexpr uint32_t asm_hook_stackIndex(uint32_t index) {
    uint32_t words[] = { 0, asm_call_argInfo<std::remove_reference_t<A>>::stackWords... }; // the 0 only keeps the array from being empty
    uint32_t sum = 0;
    for (uint32_t i = 0; i < index; i++)
        sum += words[i + 1];
    return sum;
}

// The same as a value known when compiling, so no code runs for it in the game
template<size_t Index, typename... A> constexpr uint32_t asm_hook_stackIndexOf = asm_hook_stackIndex<A...>(Index);

// The return type and the parameter types of the hook function, found by the compiler from its type
template<typename F> struct asm_hook_function;
template<typename R, typename... A> struct asm_hook_function<R(*)(A...)> {
    typedef R returnType;

    // True when the engine can call the function directly: every parameter is on the stack (plain or push<T>)
    static constexpr bool isPlainFunction = ((!std::is_reference<A>::value && asm_call_argInfo<std::remove_reference_t<A>>::reg < 0) && ...);

    // I = the indexes of the parameters (0, 1, 2, ...), each parameter is read from the frame by its index
    template<size_t... I> ASM_CALL_INLINE static R runIndexed(R (*function)(A...), uint32_t* frame, std::index_sequence<I...>) {
        (void)frame; // not used by a hook without parameters
        return function(asm_hook_load<A>(frame, asm_hook_stackIndexOf<I, A...>)...);
    }

    ASM_CALL_INLINE static R run(R (*function)(A...), uint32_t* frame) {
        static_assert(asm_call_hasUniqueRegs<std::remove_reference_t<A>...>(), "two parameters in the same register");
        static_assert(std::is_void<R>::value || std::is_floating_point<R>::value ||
            ((std::is_integral<R>::value || std::is_enum<R>::value || std::is_pointer<R>::value) && sizeof(std::conditional_t<std::is_void<R>::value, int, R>) <= 4),
            "return type must be void, an integer, an enum, a pointer or a float");
        return runIndexed(function, frame, std::index_sequence_for<A...>());
    }
};

// Called by the entry: reads the parameters from the saved registers and the stack and calls the hook
template<auto Function> __attribute__((noinline, used)) typename asm_hook_function<decltype(Function)>::returnType asm_hook_run(uint32_t* frame) {
    return asm_hook_function<decltype(Function)>::run(Function, frame);
}

#if defined(_WIN32)

// The entry: the address the engine calls. Only assembly ("naked" = the compiler adds no code of its own),
// see "How it works" above. StackBytes = bytes of the stack parameters removed at the return (ret N).
template<auto Function, int StackBytes> __attribute__((naked, used)) void asm_hook_entry() {
    __asm__(
        "push %%ebp\n"
        "mov %%esp, %%ebp\n"
        "push %%edi\n"
        "push %%esi\n"
        "push %%edx\n"
        "push %%ecx\n"
        "push %%ebx\n"
        "push %%eax\n"
        "push %%esp\n"              /* frame */
        "call %P0\n"                /* asm_hook_run<Function>(frame) */
        "add $8, %%esp\n"           /* frame and the saved eax */
        "pop %%ebx\n"
        "pop %%ecx\n"
        "pop %%edx\n"
        "pop %%esi\n"
        "pop %%edi\n"
        "pop %%ebp\n"
        "ret %1\n"
        : : "i"(asm_hook_run<Function>), "i"(StackBytes));
}

// Address of the entry of the hook function, for patch_call / patch_jump
template<auto Function, int StackBytes = 0> inline unsigned int hook() {
    return (unsigned int)&asm_hook_entry<Function, StackBytes>;
}

#else

// Linux: the functions of the game take everything on the stack and the compiler of this build has no "naked" functions,
// so there is no entry - the engine calls the hook itself. push<T> is passed exactly like a T.
template<auto Function, int StackBytes = 0> inline unsigned int hook() {
    static_assert(asm_hook_function<decltype(Function)>::isPlainFunction, "a hook with a parameter in a register is not supported on Linux");
    static_assert(StackBytes == 0, "a hook that removes its stack parameters is not supported on Linux");
    return (unsigned int)Function;
}

#endif


// Installs the hook: the call / jump at the address goes to the function.
//   patch_call<Rect_ContainsPoint>(0x0053eb09);
//   patch_call<FS_iwIwd>(ADDR(0x0043bb47, 0x080654fa));
// Returns the same as patch_call / patch_jump of patch.h.
template<auto Function, int StackBytes = 0> inline void* patch_call(unsigned int targetAddress) {
    return patch_call(targetAddress, hook<Function, StackBytes>());
}
template<auto Function, int StackBytes = 0> inline void* patch_jump(unsigned int targetAddress) {
    return patch_jump(targetAddress, hook<Function, StackBytes>());
}

#endif
