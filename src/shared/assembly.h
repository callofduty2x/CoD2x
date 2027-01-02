#ifndef ASSEMBLY_H
#define ASSEMBLY_H

/*
    The helpers of inline assembly that were here are replaced:

        ASM_CALL(RETURN(ret), 0x004c2860, 1, EDX(a), ECX(b), PUSH(c));     ->  ret = call<float*>(0x004c2860, edx(a), ecx(b), c);
                                                                                see asm_call.h
        void hook() { int time; ASM( movr, time, "esi" ); ... }            ->  void hook(esi<int> time) { ... }
        patch_call(0x0043506a, (unsigned int)hook);                             patch_call<hook>(0x0043506a);
                                                                                see asm_hook.h

    Why: they were several assembly statements with the code of the compiler between them. The compiler did not know
    about the pushed values and the loaded registers, so the result depended on how it compiled the function:
      - with optimization the calls and the hooks broke (the reason the game was built without it)
      - 1.4.7.1-test.1: a newer compiler addressed a local variable by esp at one ASM_CALL also without
        optimization, the call after the pushes read another value and the game crashed

    The old names give an error that says what to use, so code written with them (a branch made before this
    change) does not get in unnoticed.
*/

#define ASM_CALL(...)           static_assert(false, "ASM_CALL was removed, use call() / call<ReturnType>() of asm_call.h")
#define ASM_CALL_RETURN(...)    static_assert(false, "ASM_CALL_RETURN was removed, use return call<ReturnType>() of asm_call.h")
#define ASM(...)                static_assert(false, "ASM was removed: a register parameter of a hook is written as esi<int> time, see asm_hook.h; a call of the engine as call(), see asm_call.h")
#define ASM__movr(...)          static_assert(false, "ASM__movr was removed: a register parameter of a hook is written as esi<int> time, see asm_hook.h")
#define ASM__mov(...)           static_assert(false, "ASM__mov was removed, see asm_call.h and asm_hook.h")
#define ASM__push(...)          static_assert(false, "ASM__push was removed, see asm_call.h")
#define ASM__call(...)          static_assert(false, "ASM__call was removed, see asm_call.h")


// Make structure packed - remove paddding, ensure that the structure is aligned to 1 byte
#define PACKED __attribute__((__packed__))

// Make structure aligned - ensure that the structure is aligned to x bytes
#define ALIGNED(x) __attribute__((__aligned__(x)))

#endif
