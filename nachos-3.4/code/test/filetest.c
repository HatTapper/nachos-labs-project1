#include "syscall.h"

int main()
{
    int fd;

    Create("../test/data.txt");
    fd = Open("../test/data.txt");
    if (fd < 2)
        Exit(1); /* Open failed */

    Close(fd); /* should succeed */
    Close(fd); /* double close: ignored here */

    fd = Open("../test/nonexistent");
    if (fd != -1)
        Exit(3); /* should fail */

    Exit(0);
    return 0;
}