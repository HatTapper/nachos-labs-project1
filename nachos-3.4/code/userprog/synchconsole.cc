#include "copyright.h"
#include "synchconsole.h"
#include "console.h"
#include "synch.h"

// we have to smuggle the synch console through the int-only callArg of the Console class when defining interrupt callbacks
static void SynchReadAvail(int arg)
{
    ((SynchConsole *)arg)->ReadAvail();
}

static void SynchWriteDone(int arg)
{
    ((SynchConsole *)arg)->WriteDone();
}

SynchConsole::SynchConsole(char *readFile, char *writeFile)
{
    readAvail = new Semaphore("synch console read avail", 0);
    writeDone = new Semaphore("synch console write done", 0);
    readLock = new Lock("synch console read lock");
    writeLock = new Lock("synch console write lock");
    console = new Console(readFile, writeFile, SynchReadAvail, SynchWriteDone, (int)this);
}

SynchConsole::~SynchConsole()
{
    delete console;
    delete readAvail;
    delete writeDone;
    delete readLock;
    delete writeLock;
}

char SynchConsole::GetChar()
{
    readLock->Acquire();
    readAvail->P();

    char ch = console->GetChar();

    readLock->Release();

    return ch;
}

void SynchConsole::PutChar(char ch)
{
    writeLock->Acquire();

    console->PutChar(ch);

    writeDone->P();
    writeLock->Release();
}

void SynchConsole::ReadAvail()
{
    readAvail->V();
}

void SynchConsole::WriteDone()
{
    writeDone->V();
}