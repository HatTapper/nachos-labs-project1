#include "syscall.h"

int main()
{
    char buf[16];
    int n;

    Write("type: ", 6, ConsoleOutput);
    n = Read(buf, 16, ConsoleInput);
    Write(buf, n, ConsoleOutput);

    Exit(0);
    return 0;
}