#include <debug.h>
#include <kernel.h>
#include <sifrpc.h>

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    sceSifInitRpc(0);
    init_scr();

    scr_printf("D2R\n");
    scr_printf("PS2 dance game\n");
    scr_printf("boot ok\n");

    SleepThread();
    return 0;
}
