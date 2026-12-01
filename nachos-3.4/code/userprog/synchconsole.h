#ifndef SYNCHCONSOLE_H
#define SYNCHCONSOLE_H

#include "copyright.h"

class Console;
class Semaphore;
class Lock;

class SynchConsole
{
public:
    SynchConsole(char *readFile, char *writeFile);
    ~SynchConsole();

    char GetChar();        // block until char arrives
    void PutChar(char ch); // blocks until char is written

    void ReadAvail(); // called from interrupt handler
    void WriteDone(); // called from interrupt handler

private:
    Console *console;
    Semaphore *readAvail;
    Semaphore *writeDone;
    Lock *readLock;  // one reader at a time
    Lock *writeLock; // one writer at a time
};

#endif
