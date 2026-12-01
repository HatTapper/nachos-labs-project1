#include "syscall.h"

int main()
{
    Write("hello\n", 6, ConsoleOutput);

    Exit(0);
    return 0;
}