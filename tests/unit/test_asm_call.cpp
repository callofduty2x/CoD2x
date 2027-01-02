/*
 * Unit tests of the calls of engine functions: call<>() of src/shared/asm_call.h with eax(), push(), ...
 * The "engine" functions are fakes written in assembly with the calling conventions of the game.
 * No game is needed: python tests/test_asm_call.py
 *
 * Tested at every optimization level.
 */

#include <stdio.h>
#include <string.h>

#define WL(win, linux) win  // from shared.h

#include "../../src/shared/asm_call.h"

static int checks = 0, failed = 0;

static void check(bool ok, const char* text)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL %s\n", text);
    }
}

struct vec3 { float x, y, z; };
struct netadr { int type; int ip; int port; int ipx[2]; }; // 5 values, like netaddr_s

extern "C" {
    // int (a @ eax, b @ ebx, c @ ecx, d @ edx, e @ esi, f @ edi, g, h)   returns the digits "hgfedcba"
    void fake_regs() asm("fake_regs");
    // char* (char* out @ eax, char* in @ edx, int size)                   copies in to out, returns out
    void fake_copy() asm("fake_copy");
    // bool (int health @ esi)                                             sets only al
    void fake_isAlive() asm("fake_isAlive");
    // float (float* a @ eax, vec3 b)                                      returns a[0] + b.x + b.y + b.z in st0
    void fake_sum() asm("fake_sum");
    // int (int a, int b, int c)                                           removes its parameters from the stack (stdcall)
    void fake_add() asm("fake_add");
    // int (int value)                                                     returns all 32 bits of the stack value
    void fake_stackValue() asm("fake_stackValue");
    // int (int mode @ eax, netadr adr)                                    returns mode + adr.type + adr.ip + adr.port + adr.ipx[1]
    void fake_netadr() asm("fake_netadr");
    // int ()                                                              returns 1234
    void fake_noParams() asm("fake_noParams");
}
asm(R"(
.text
fake_regs:
    imul $10, %ebx, %ebx
    add %ebx, %eax
    imul $100, %ecx, %ecx
    add %ecx, %eax
    imul $1000, %edx, %edx
    add %edx, %eax
    imul $10000, %esi, %esi
    add %esi, %eax
    imul $100000, %edi, %edi
    add %edi, %eax
    imul $1000000, 4(%esp), %ecx
    add %ecx, %eax
    imul $10000000, 8(%esp), %ecx
    add %ecx, %eax
    mov $0xdead, %ecx
    mov $0xbeef, %edx
    ret
fake_copy:
    push %esi
    push %edi
    mov %eax, %edi
    mov %edx, %esi
    mov 12(%esp), %ecx
    rep movsb
    pop %edi
    pop %esi
    mov $0xdead, %ecx
    mov $0xbeef, %edx
    ret
fake_isAlive:
    mov $0x12345600, %eax
    test %esi, %esi
    setg %al
    ret
fake_sum:
    flds (%eax)
    fadds 4(%esp)
    fadds 8(%esp)
    fadds 12(%esp)
    ret
fake_add:
    mov 4(%esp), %eax
    add 8(%esp), %eax
    add 12(%esp), %eax
    ret $12
fake_stackValue:
    mov 4(%esp), %eax
    ret
fake_netadr:
    add 4(%esp), %eax
    add 8(%esp), %eax
    add 12(%esp), %eax
    add 20(%esp), %eax
    ret
fake_noParams:
    mov $1234, %eax
    ret
)");

#define FAKE(name) ((uint32_t)&name)

// A wrapper like the ones in cod2_*.h
inline int wrapper_regs(int a, int b, int c, int d, int e, int f, int g, int h) {
    return call<int>(FAKE(fake_regs), eax(a), ebx(b), ecx(c), edx(d), esi(e), edi(f), g, h);
}

__attribute__((noinline)) static void test_asm_call(int one)
{
    // Values the compiler keeps in registers over the calls
    int keep1 = one * 3, keep2 = one * 7, keep3 = one * 11;
    char out[16];
    vec3 end = { 2, 3, 4 };
    float start[3] = { 1, 0, 0 };
    netadr adr = { 1, 2, 3, { 4, 5 } };

    for (int i = 0; i < 100; i++) {
        check(call<int>(FAKE(fake_regs), eax(one), ebx(one + 1), ecx(one + 2), edx(one + 3), esi(one + 4), edi(one + 5), push(one + 6), one + 7) == 87654321,
            "asm_call: six registers and two stack values");
        check(wrapper_regs(1, 2, 3, 4, 5, 6, 7, 8) == 87654321, "asm_call: in an inline wrapper");
        check(call<int>(FAKE(fake_regs), WL(eax, push)(1), ebx(2), ecx(3), edx(4), esi(5), edi(6), 7, 8) == 87654321, "asm_call: WL(eax, push)");

        call<void>(FAKE(fake_copy), eax(out), edx("eyza"), 5);
        check(strcmp(out, "eyza") == 0, "asm_call: array, string literal and number as arguments");
        call(FAKE(fake_copy), eax(out), edx("short"), 6);
        check(strcmp(out, "short") == 0, "asm_call: without a return type");
        call(FAKE(fake_noParams));
        check(call<char*>(FAKE(fake_copy), eax(out), edx("CoD2x"), 6) == out && strcmp(out, "CoD2x") == 0, "asm_call: pointer return");

        check(call<bool>(FAKE(fake_isAlive), esi(100)) == true, "asm_call: bool return true");
        check(call<bool>(FAKE(fake_isAlive), esi(0)) == false, "asm_call: bool return false with the rest of eax set");

        check(call<float>(FAKE(fake_sum), eax(start), end) == 10.0f, "asm_call: float return, struct by value");
        check(call<int>(FAKE(fake_add), 1, 2, 3) == 6, "asm_call: the function removes its stack parameters");
        check(call<int>(FAKE(fake_netadr), eax(10), adr) == 21, "asm_call: struct of 5 values");
        check(call<int>(FAKE(fake_noParams)) == 1234, "asm_call: no parameters");

        check(call<int>(FAKE(fake_stackValue), (char)-1) == -1, "asm_call: char extended to 32 bits");
        check(call<int>(FAKE(fake_stackValue), (uint8_t)200) == 200, "asm_call: uint8_t extended to 32 bits");
        check(call<int>(FAKE(fake_stackValue), true) == 1, "asm_call: bool extended to 32 bits");
        check(call<int>(FAKE(fake_stackValue), nullptr) == 0, "asm_call: nullptr");
        check(call<int16_t>(FAKE(fake_stackValue), 0x12348000) == -32768, "asm_call: 16 bit return");
    }
    check(keep1 == 3 && keep2 == 7 && keep3 == 11, "asm_call: the values of the caller survive");
}

int main(int argc, char**)
{
    test_asm_call(argc);

    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
