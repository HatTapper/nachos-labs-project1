#include "syscall.h"

int main()
{
    int fd;
    int n;
    char buf[16];

    /* Create, Open, Write, Close */
    Create("../test/rw.txt");
    fd = Open("../test/rw.txt");
    if (fd < 2)
        Exit(1);
    Write("hello file\n", 11, fd);
    Close(fd);
    Close(fd); /* double close, kernel returns -1 */

    /* the table survived the double close, so the slot is reused */
    fd = Open("../test/rw.txt");
    if (fd != 2)
        Exit(2);

    /* Read the data back and echo it */
    n = Read(buf, 16, fd);
    if (n != 11)
        Exit(3);
    Write(buf, n, ConsoleOutput);

    /* error cases */
    if (Read(buf, 16, fd) != 0) /* end of file */
        Exit(4);
    if (Read((char *)100000, 4, fd) != -1) /* bad buffer */
        Exit(5);
    if (Read(buf, 16, ConsoleOutput) != -1) /* wrong console direction */
        Exit(6);
    if (Read(buf, -1, fd) != -1) /* bad size */
        Exit(7);

    Close(fd);
    if (Read(buf, 16, fd) != -1) /* closed fd */
        Exit(8);
    if (Open("../test/nonexistent") != -1) /* missing file */
        Exit(9);

    Exit(0);
    return 0;
}