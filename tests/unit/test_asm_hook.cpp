/*
 * Unit tests of the hooks: hook<function>() of src/shared/asm_hook.h, functions with parameters like esi<int>.
 * The "engine" that calls the hooks is a fake written in assembly: it sets the registers and the stack, calls the
 * entry of the hook and checks the registers after it. No game is needed: python tests/test_asm_call.py
 *
 * Windows only (the Linux functions take everything on the stack), tested at every optimization level.
 */

#include <stdio.h>
#include <string.h>

#define WL(win, linux) win  // from shared.h

#include "../../src/shared/asm_hook.h"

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

// What the fake engine expects in edx after the hook (4 = not changed)
int fake_expectEdx asm("fake_expectEdx") = 4;
// eax the fake engine calls the hook with
int fake_eax asm("fake_eax") = 1;

extern "C" {
    // int (void* entry)    calls entry with eax = fake_eax, ebx = 2, ecx = 3, edx = 4, esi = 5, edi = 6 and the stack
    //                      values 7, 8. Returns eax of the hook, or 0xbad when the hook changed ebx, ecx, edx, esi, edi or ebp.
    int fake_engine(unsigned int entry) asm("fake_engine");
    // float (void* entry)  calls entry with eax = address of the floats { 1, 0, 0 } and the struct { 2, 3, 4 } on the stack
    float fake_engineFloat(unsigned int entry) asm("fake_engineFloat");
    // int (void* entry)    calls entry with eax = 10 and the struct { 1, 2, 3, { 4, 5 } } on the stack
    int fake_engineNetadr(unsigned int entry) asm("fake_engineNetadr");
    // int (void* entry)    calls entry with 3 stack values 1, 2, 3 that the hook removes itself (ret 12).
    //                      Returns eax of the hook, or 0xbad when the stack was not cleaned.
    int fake_engineStdcall(unsigned int entry) asm("fake_engineStdcall");
    // int (a @ eax, b @ ebx, c @ ecx, d @ edx, e @ esi, f @ edi, g, h)   returns the digits "hgfedcba"
    void fake_regs() asm("fake_regs");
}
asm(R"(
.data
fake_floats: .float 1, 0, 0
.text
fake_engine:
    push %ebx
    push %esi
    push %edi
    push %ebp
    mov 20(%esp), %ebp
    mov fake_eax, %eax
    mov $2, %ebx
    mov $3, %ecx
    mov $4, %edx
    mov $5, %esi
    mov $6, %edi
    push $8
    push $7
    call *%ebp
    add $8, %esp
    cmp 20(%esp), %ebp
    jne 1f
    cmp $2, %ebx
    jne 1f
    cmp $3, %ecx
    jne 1f
    cmp fake_expectEdx, %edx
    jne 1f
    cmp $5, %esi
    jne 1f
    cmp $6, %edi
    je 2f
1:  mov $0xbad, %eax
2:  pop %ebp
    pop %edi
    pop %esi
    pop %ebx
    ret
fake_engineFloat:
    mov 4(%esp), %ecx
    mov $fake_floats, %eax
    push $0x40800000
    push $0x40400000
    push $0x40000000
    call *%ecx
    add $12, %esp
    ret
fake_engineNetadr:
    mov 4(%esp), %ecx
    mov $10, %eax
    push $5
    push $4
    push $3
    push $2
    push $1
    call *%ecx
    add $20, %esp
    ret
fake_engineStdcall:
    push %ebx
    mov 8(%esp), %ecx
    mov %esp, %ebx
    push $3
    push $2
    push $1
    call *%ecx
    cmp %esp, %ebx
    je 1f
    mov %ebx, %esp
    mov $0xbad, %eax
1:  pop %ebx
    ret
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
)");

#define FAKE(name) ((uint32_t)&name)

// Uses all registers, so a hook that calls it has them changed when it returns
__attribute__((noinline)) static int useRegisters(int value)
{
    char text[64];
    snprintf(text, sizeof(text), "%d %d %d", value, value * 3, value * 7);
    return (int)strlen(text) * 0 + value;
}


// All registers and two stack values
static int hook_regs(eax<int> a, ebx<int> b, ecx<int> c, edx<int> d, esi<int> e, edi<int> f, int g, int h)
{
    useRegisters(a);
    return a + b * 10 + c * 100 + d * 1000 + e * 10000 + f * 100000 + g * 1000000 + h * 10000000;
}

// Registers between the stack parameters, in another order than the registers are saved
static int hook_mixed(int g, edi<int> f, ebx<int> b, int h, eax<int> a)
{
    return useRegisters(a) + b * 10 + f * 100000 + g * 1000000 + h * 10000000;
}

// Only stack parameters / no parameters
static int hook_stack(int g, int h) { return useRegisters(g) * 10 + h; }
static int hook_none() { return useRegisters(1234); }

// The values are passed on to an engine function: in their registers, in another register and on the stack
static int hook_callOriginal(eax<int> a, ebx<int> b, ecx<int> c, edx<int> d, esi<int> e, edi<int> f, int g, int h)
{
    useRegisters(a);
    return call<int>(FAKE(fake_regs), eax(a), ebx(b), ecx(c), edx(d), esi(e), edi(f), g, h);
}
static int hook_callSwapped(eax<int> a, ebx<int> b, ecx<int> c, edx<int> d, esi<int> e, edi<int> f, int g, int h)
{
    return call<int>(FAKE(fake_regs), eax(b), ebx(a), ecx(c), edx(d), esi(g), edi(f), push(e), h);
}
// Passed on as they are: each value goes back to the place it came from
static int hook_callSame(eax<int> a, ebx<int> b, ecx<int> c, edx<int> d, esi<int> e, edi<int> f, push<int> g, int h)
{
    useRegisters(a);
    return call<int>(FAKE(fake_regs), a, b, c, d, e, f, g, h);
}

// push<T>: a stack parameter written like a register (WL(eax, push)<T> of a hook of both platforms)
static int hook_pushType(push<int> g, edi<int> f, ebx<int> b, push<int> h, eax<int> a)
{
    return useRegisters(a) + b * 10 + f * 100000 + g * 1000000 + h * 10000000;
}

// ebp<T>: a value the engine keeps in ebp at the call (the fake engine calls through ebp: it is the address of the entry)
static unsigned int hook_ebpExpected = 0;
static int hook_ebp(esi<int> e, ebp<unsigned int> base, int g)
{
    useRegisters(e);
    return (base == hook_ebpExpected ? 100 : 0) + e * 10 + g;
}

// Used like the value: assigned, compared, calculated with, a pointer
static int hook_likeValue(eax<const vec3*> start, ecx<int> c, esi<int> e)
{
    if (c == 3 && e > 4)
        e = e + c;      // 8
    e++;                // 9
    int array[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    return array[e] + (start != NULL ? 100 : 0) + (int)start->x * 1000;
}

// Registers smaller than 32 bits: only the low bits are read
static int hook_narrow(eax<bool> flag, ecx<char> c, edx<int16_t> d, esi<uint8_t> e) { return (flag ? 1000 : 0) + c + d + e; }
static bool hook_returnBool(eax<int> a) { return a > 0; }
static int16_t hook_returnShort() { return -2; }

// The register has the value written by the hook when it returns
static void hook_output(edx<int>& d, int g) { useRegisters(g); d = d * 10 + g; }

// Float return, struct by value
static float hook_float(eax<const float*> a, vec3 b) { return a[0] + b.x + b.y + b.z + (float)useRegisters(0); }
static double hook_double(eax<const float*> a, vec3 b) { return a[0] + b.x + b.y + b.z + 0.5; }
static int hook_netadr(eax<int> mode, netadr adr) { return mode + adr.type + adr.ip + adr.port + adr.ipx[1]; }

// Removes its 3 stack parameters itself
static int hook_stdcall(int a, int b, int c) { return useRegisters(a) + b * 10 + c * 100; }

// A void hook returns what its last call left in eax, like the old hooks
static void hook_void(eax<int> a) { useRegisters(a + 41); }


__attribute__((noinline)) static void test_asm_hook(int one)
{
    int keep1 = one * 3, keep2 = one * 7, keep3 = one * 11;

    for (int i = 0; i < 100; i++) {
        check(fake_engine(hook<hook_regs>()) == 87654321, "hook: six registers and two stack values");
        check(fake_engine(hook<hook_mixed>()) == 87600021, "hook: registers between the stack parameters");
        check(fake_engine(hook<hook_stack>()) == 78, "hook: only stack parameters");
        check(fake_engine(hook<hook_none>()) == 1234, "hook: no parameters");
        check(fake_engine(hook<hook_callOriginal>()) == 87654321, "hook: values passed on to the engine");
        check(fake_engine(hook<hook_callSwapped>()) == 85674312, "hook: values passed on in other places");
        check(fake_engine(hook<hook_callSame>()) == 87654321, "hook: values passed on as they are");
        check(fake_engine(hook<hook_pushType>()) == 87600021, "hook: push<T> parameters");
        check(hook_pushType(7, 6, 2, 8, 1) == 87600021, "hook: called by our code with plain values");
        hook_ebpExpected = hook<hook_ebp>();
        check(fake_engine(hook<hook_ebp>()) == 157, "hook: ebp<T> parameter");
        static const vec3 start = { 1, 2, 3 };
        fake_eax = (int)&start;
        check(fake_engine(hook<hook_likeValue>()) == 1109, "hook: used like the value");

        fake_eax = 0x12345601;
        check(fake_engine(hook<hook_narrow>()) == 1000 + 3 + 4 + 5, "hook: bool true and small integers");
        fake_eax = 0x12345600;
        check(fake_engine(hook<hook_narrow>()) == 3 + 4 + 5, "hook: bool false with the rest of eax set");
        check((fake_engine(hook<hook_returnBool>()) & 0xff) == 1, "hook: bool return");
        fake_eax = 1;
        check((int16_t)fake_engine(hook<hook_returnShort>()) == -2, "hook: 16 bit return");

        fake_expectEdx = 47;
        check(fake_engine(hook<hook_output>()) != 0xbad, "hook: register written by reference");
        fake_expectEdx = 4;

        check(fake_engineFloat(hook<hook_float>()) == 10.0f, "hook: float return, struct by value");
        check(fake_engineFloat(hook<hook_double>()) == 10.5f, "hook: double return");
        check(fake_engineNetadr(hook<hook_netadr>()) == 21, "hook: struct of 5 values");
        check(fake_engineStdcall(hook<hook_stdcall, 12>()) == 321, "hook: removes its stack parameters");
        check(fake_engine(hook<hook_void>()) == 42, "hook: void keeps eax of its last call");

        // Called by call<>() like the engine does
        check(call<int>(hook<hook_regs>(), eax(one), ebx(2), ecx(3), edx(4), esi(5), edi(6), 7, 8) == 87654321, "hook: called by call");
    }
    check(keep1 == 3 && keep2 == 7 && keep3 == 11, "hook: the values of the caller survive");
}

int main(int argc, char**)
{
    test_asm_hook(argc);

    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
