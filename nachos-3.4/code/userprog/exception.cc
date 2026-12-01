// exception.cc
//	Entry point into the Nachos kernel from user programs.
//	There are two kinds of things that can cause control to
//	transfer back to here from user code:
//
//	syscall -- The user code explicitly requests to call a procedure
//	in the Nachos kernel.  Right now, the only function we support is
//	"Halt".
//
//	exceptions -- The user code does something that the CPU can't handle.
//	For instance, accessing memory that doesn't exist, arithmetic errors,
//	etc.
//
//	Interrupts (which can also cause control to transfer from user
//	code into the Nachos kernel) are handled elsewhere.
//
// For now, this only handles the Halt() system call.
// Everything else core dumps.
//
// Copyright (c) 1992-1993 The Regents of the University of California.
// All rights reserved.  See copyright.h for copyright notice and limitation
// of liability and disclaimer of warranty provisions.

#include "copyright.h"
#include "system.h"
#include "syscall.h"
#include "system.h"
#include "logger.h"
#include "synchconsole.h"

//----------------------------------------------------------------------
// ExceptionHandler
// 	Entry point into the Nachos kernel.  Called when a user program
//	is executing, and either does a syscall, or generates an addressing
//	or arithmetic exception.
//
// 	For system calls, the following is the calling convention:
//
// 	system call code -- r2
//		arg1 -- r4
//		arg2 -- r5
//		arg3 -- r6
//		arg4 -- r7
//
//	The result of the system call, if any, must be put back into r2.
//
// And don't forget to increment the pc before returning. (Or else you'll
// loop making the same system call forever!
//
//	"which" is the kind of exception.  The list of possible exceptions
//	are in machine.h.
//----------------------------------------------------------------------

// tracks the total amount of living processes in the operating system at any given time
// set to one on startup, once it hits 0 it halts the system
int liveProcesses = 0;

static bool bufferInBounds(AddrSpace *space, int bufAddr, int size)
{
    int limit = (int)(space->GetNumPages() * PageSize);

    bool startOk = bufAddr >= 0;
    bool sizeOk = size > 0 && size <= limit;
    bool endOk = sizeOk && bufAddr <= limit - size; // avoids overflow in bufAddr + size

    return startOk && sizeOk && endOk;
}

void doExit(int status)
{
    // no context switch during cleanup
    interrupt->SetLevel(IntOff);

    // Manage PCB memory As a parent process
    PCB *pcb = currentThread->space->pcb;
    Logger::LogExit(currentThread->space->pcb->pid, status);

    pcb->exitStatus = status;
    pcb->CloseAllFiles();
    // Delete exited children and set parent null for non-exited ones
    pcb->DeleteExitedChildrenSetParentNull();

    pcb->exited = true;

    // Manage PCB memory As a child process
    if (pcb->parent == NULL)
        pcbManager->DeallocatePCB(pcb);

    // Delete address space only after use is completed
    delete currentThread->space;

    // end execution of the machine once all processes are complete
    if (--liveProcesses == 0)
    {
        interrupt->Halt();
    }

    // Finish current thread only after all the cleanup is done
    // because currentThread marks itself to be destroyed (by a different thread)
    // and then puts itself to sleep -- thus anything after this statement will not be executed!
    currentThread->Finish();
}

void incrementPC()
{
    int oldPCReg = machine->ReadRegister(PCReg);

    machine->WriteRegister(PrevPCReg, oldPCReg);
    machine->WriteRegister(PCReg, oldPCReg + 4);
    machine->WriteRegister(NextPCReg, oldPCReg + 8);
}

void childFunction(int pid)
{
    currentThread->RestoreUserState();    // saved registers of the child
    currentThread->space->RestoreState(); // child's page table

    machine->Run();

    // shouldn't ever run
    ASSERT(FALSE);
}

int doFork(int functionAddr)
{
    AddrSpace *parentSpace = currentThread->space;
    PCB *parentPcb = parentSpace->pcb;

    // build the child context
    AddrSpace *childSpace = new AddrSpace(parentSpace);
    if (!childSpace->valid)
    {
        delete childSpace;
        return -1;
    }

    PCB *childPcb = pcbManager->AllocatePCB();
    if (childPcb == NULL)
    {
        delete childSpace;
        return -1;
    }

    Thread *childThread = new Thread("childThread");
    childThread->space = childSpace;
    childSpace->pcb = childPcb;
    childPcb->thread = childThread;
    childPcb->parent = parentPcb;
    parentPcb->AddChild(childPcb);

    // overwrite machine registers for child
    IntStatus oldLevel = interrupt->SetLevel(IntOff);
    currentThread->SaveUserState();
    machine->WriteRegister(PCReg, functionAddr);
    machine->WriteRegister(PrevPCReg, functionAddr - 4);
    machine->WriteRegister(NextPCReg, functionAddr + 4);
    childThread->SaveUserState();
    currentThread->RestoreUserState();
    interrupt->SetLevel(oldLevel);

    int childPid = childPcb->pid;
    Logger::LogFork(parentPcb->pid, functionAddr, childSpace->GetNumPages());

    liveProcesses++;

    // let the child go
    childThread->Fork(childFunction, 0);

    return childPid;
}

int doExec(char *filename)
{
    AddrSpace *oldSpace = currentThread->space;
    PCB *pcb = oldSpace->pcb;

    Logger::LogExec(pcb->pid, filename);

    OpenFile *executable = fileSystem->Open(filename);
    delete[] filename;

    if (executable == nullptr)
        return -1;

    // the old image is about to be freed, so we count the pages as available
    // this way, we can take full advantage of the limited memory space
    int needed = AddrSpace::PagesNeeded(executable);
    if (needed == -1 ||
        needed > (int)(mm->GetFreePageCount() + oldSpace->GetNumPages()))
    {
        DEBUG('a', "Exec: not a valid program or not enough memory\n");
        delete executable;
        return -1;
    }

    IntStatus oldLevel = interrupt->SetLevel(IntOff);

    currentThread->space = NULL;
    delete oldSpace; // returns its frames to mm

    AddrSpace *space = new AddrSpace(executable);
    delete executable;

    // if this ever fails, the caller is already gone
    ASSERT(space->valid);

    space->pcb = pcb;
    currentThread->space = space;

    interrupt->SetLevel(oldLevel);

    space->InitRegisters();
    space->RestoreState();

    machine->Run();
    ASSERT(FALSE);
    return 0;
}

int doJoin(int pid)
{

    // 1. Check if this is a valid pid and return -1 if not
    PCB *joinPCB = pcbManager->GetPCB(pid);
    if (joinPCB == NULL)
        return -1;

    // 2. Check if pid is a child of current process
    PCB *pcb = currentThread->space->pcb;
    if (pcb != joinPCB->parent)
        return -1;

    // 3. Yield until joinPCB has not exited
    while (!joinPCB->HasExited())
        currentThread->Yield();

    // 4. Store status and delete joinPCB
    int status = joinPCB->exitStatus;
    pcb->RemoveChild(joinPCB);
    pcbManager->DeallocatePCB(joinPCB);

    // 5. return status
    return status;
}

int doKill(int pid)
{
    IntStatus oldLevel = interrupt->SetLevel(IntOff);

    // 1. Check if the pid is valid and if not, return -1
    PCB *pcb = pcbManager->GetPCB(pid);
    if (pcb == NULL || pcb->HasExited())
    {
        Logger::LogKill(currentThread->space->pcb->pid, pid, false);
        interrupt->SetLevel(oldLevel);

        return -1;
    }

    // 2. IF pid is self, then just exit the process
    if (pcb == currentThread->space->pcb)
    {
        doExit(0);
        interrupt->SetLevel(oldLevel);

        return 0;
    }

    // 3. Valid kill, pid exists and not self, do cleanup similar to Exit
    // However, change references from currentThread to the target thread
    // pcb->thread is the target thread
    Thread *target = pcb->thread;
    pcb->exitStatus = -1;
    pcb->CloseAllFiles();
    pcb->DeleteExitedChildrenSetParentNull();
    pcb->exited = true;
    if (pcb->parent == NULL)
        pcbManager->DeallocatePCB(pcb);
    delete target->space;
    target->space = NULL;

    // 4. Set thread to be destroyed.
    scheduler->RemoveThread(target);
    delete target;

    Logger::LogKill(currentThread->space->pcb->pid, pid, true);

    // can't be set to 0 here, since another process is always calling kill
    // on another, self kills route through doExit
    liveProcesses--;

    // 5. return 0 for success!
    interrupt->SetLevel(oldLevel);
    return 0;
}

void doYield()
{
    currentThread->Yield();
}

// This implementation (discussed in one of the videos) is broken!
// Try and figure out why.
char *readString1(int virtAddr)
{

    unsigned int pageNumber = virtAddr / 128;
    unsigned int pageOffset = virtAddr % 128;
    unsigned int frameNumber = machine->pageTable[pageNumber].physicalPage;
    unsigned int physicalAddr = frameNumber * 128 + pageOffset;

    char *string = &(machine->mainMemory[physicalAddr]);

    return string;
}

// This implementation is correct!
// perform MMU translation to access physical memory
char *readString(int virtualAddr)
{
    int i = 0;
    char *str = new char[256];
    unsigned int physicalAddr = currentThread->space->Translate(virtualAddr);

    // Need to get one byte at a time since the string may straddle multiple pages that are not guaranteed to be contiguous in the physicalAddr space
    bcopy(&(machine->mainMemory[physicalAddr]), &str[i], 1);
    while (str[i] != '\0' && i != 256 - 1)
    {
        virtualAddr++;
        i++;
        physicalAddr = currentThread->space->Translate(virtualAddr);
        bcopy(&(machine->mainMemory[physicalAddr]), &str[i], 1);
    }
    if (i == 256 - 1 && str[i] != '\0')
    {
        str[i] = '\0';
    }

    return str;
}

void doCreate(char *fileName)
{
    fileSystem->Create(fileName, 0);
}

int doWrite(int bufAddr, int size, int id)
{
    AddrSpace *space = currentThread->space;

    if (id < 0 || id == ConsoleInput || !bufferInBounds(space, bufAddr, size))
    {
        return -1;
    }

    // stdout path
    if (id == ConsoleOutput)
    {
        for (int i = 0; i < size; i++)
        {
            char ch;
            bcopy(&(machine->mainMemory[space->Translate(bufAddr + i)]), &ch, 1);
            synchConsole->PutChar(ch);
        }
        return size;
    }

    // filesystem path
    OpenFile *f = space->pcb->GetFile(id);
    if (f == NULL)
    {
        return -1;
    }

    char *kbuf = new char[size];
    for (int i = 0; i < size; i++)
    {
        bcopy(&(machine->mainMemory[space->Translate(bufAddr + i)]), &kbuf[i], 1);
    }

    int n = f->Write(kbuf, size);
    delete[] kbuf;

    return n;
}

int doRead(int bufAddr, int size, int id)
{
    AddrSpace *space = currentThread->space;

    if (id < 0 || id == ConsoleOutput || !bufferInBounds(space, bufAddr, size))
    {
        return -1;
    }

    // stdin path
    if (id == ConsoleInput)
    {
        int i;
        for (i = 0; i < size; i++)
        {
            char ch = synchConsole->GetChar();
            bcopy(&ch, &(machine->mainMemory[space->Translate(bufAddr + i)]), 1);

            if (ch == '\n')
            {
                i++;
                break; // stops at end of line
            }
        }
        return i;
    }

    // filesystem path
    OpenFile *f = space->pcb->GetFile(id);
    if (f == NULL)
    {
        return -1;
    }

    char *kbuf = new char[size];
    int n = f->Read(kbuf, size); // 0 at end of file
    for (int i = 0; i < n; i++)
    {
        bcopy(&kbuf[i], &(machine->mainMemory[space->Translate(bufAddr + i)]), 1);
    }
    delete[] kbuf;

    return n;
}

// given a SC define, returns the stringified name
static const char *getSyscallName(int type)
{
    switch (type)
    {
    case SC_Halt:
        return "Halt";
    case SC_Create:
        return "Create";
    case SC_Fork:
        return "Fork";
    case SC_Yield:
        return "Yield";
    case SC_Exit:
        return "Exit";
    case SC_Exec:
        return "Exec";
    case SC_Join:
        return "Join";
    case SC_Kill:
        return "Kill";
    case SC_Write:
        return "Write";
    case SC_Read:
        return "Read";
    case SC_Open:
        return "Open";
    case SC_Close:
        return "Close";
    default:
        return NULL;
    }
}

int doOpen(char *name)
{
    OpenFile *f = fileSystem->Open(name);
    delete[] name;

    if (f == NULL)
    {
        return -1;
    }

    int fd = currentThread->space->pcb->AddFile(f);
    if (fd == -1)
    {
        delete f;
    }

    return fd;
}

int doClose(int fd)
{
    return currentThread->space->pcb->RemoveFile(fd);
}

void ExceptionHandler(ExceptionType which)
{
    int type = machine->ReadRegister(2);

    if (which != SyscallException)
    {
        printf("Unexpected user mode exception %d %d\n", which, type);
        ASSERT(FALSE);
        return;
    }

    const char *syscallName = getSyscallName(type);
    if (syscallName != NULL)
    {
        Logger::LogSyscall(currentThread->space->pcb->pid, syscallName);
    }

    switch (type)
    {
    case SC_Halt:
    {
        DEBUG('a', "Shutdown, initiated by user program.\n");
        interrupt->Halt();
        break;
    }

    case SC_Exit:
    {
        doExit(machine->ReadRegister(4)); // does not return
        break;
    }

    case SC_Fork:
    {
        machine->WriteRegister(2, doFork(machine->ReadRegister(4)));
        incrementPC();
        break;
    }

    case SC_Exec:
    {
        char *fileName = readString(machine->ReadRegister(4));
        int ret = doExec(fileName); // only returns on failure

        machine->WriteRegister(2, ret);
        incrementPC();
        break;
    }

    case SC_Join:
    {
        machine->WriteRegister(2, doJoin(machine->ReadRegister(4)));
        incrementPC();
        break;
    }

    case SC_Kill:
    {
        machine->WriteRegister(2, doKill(machine->ReadRegister(4)));
        incrementPC();
        break;
    }

    case SC_Yield:
    {
        doYield();
        incrementPC();
        break;
    }

    case SC_Create:
    {
        char *fileName = readString(machine->ReadRegister(4));
        doCreate(fileName);
        delete[] fileName;

        incrementPC();
        break;
    }

    case SC_Write:
    {
        machine->WriteRegister(2, doWrite(machine->ReadRegister(4), machine->ReadRegister(5), machine->ReadRegister(6)));
        incrementPC();
        break;
    }

    case SC_Read:
    {
        machine->WriteRegister(2, doRead(machine->ReadRegister(4),
                                         machine->ReadRegister(5),
                                         machine->ReadRegister(6)));
        incrementPC();
        break;
    }

    case SC_Open:
    {
        char *name = readString(machine->ReadRegister(4));
        machine->WriteRegister(2, doOpen(name));
        incrementPC();
        break;
    }

    case SC_Close:
    {
        machine->WriteRegister(2, doClose(machine->ReadRegister(4)));
        incrementPC();
        break;
    }

    default:
    {
        printf("Unexpected syscall %d\n", type);
        ASSERT(FALSE);
        break;
    }
    }
}
