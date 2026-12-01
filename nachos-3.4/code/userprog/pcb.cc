#include "pcb.h"
#include "filesys.h"

static bool fdInBounds(int fd)
{
    return (fd >= 2 && fd < MaxOpenFiles);
}

PCB::PCB(int id)
{

    pid = id;
    parent = NULL;
    children = new List();
    thread = NULL;
    exitStatus = 0;
    exited = false;

    for (int i = 0; i < MaxOpenFiles; i++)
    {
        files[i] = NULL;
    }
}

PCB::~PCB()
{
    CloseAllFiles(); // just in case!
    delete children;
}

void PCB::AddChild(PCB *pcb)
{

    children->Append(pcb);
}

int PCB::RemoveChild(PCB *pcb)
{

    return children->RemoveItem(pcb);
}

bool PCB::HasExited()
{
    return exited;
}

int PCB::AddFile(OpenFile *f)
{
    for (int i = 2; i < MaxOpenFiles; i++)
    {
        if (files[i] == NULL)
        {
            files[i] = f;
            return i;
        }
    }

    // is full
    return -1;
}

OpenFile *PCB::GetFile(int fd)
{
    if (!fdInBounds(fd))
    {
        return NULL;
    }

    return files[fd];
}

int PCB::RemoveFile(int fd)
{
    if (!fdInBounds(fd) || files[fd] == NULL)
    {
        return NULL;
    }

    delete files[fd];
    files[fd] = NULL;

    return 0;
}

void PCB::CloseAllFiles()
{
    for (int i = 2; i < MaxOpenFiles; i++)
    {
        if (files[i] != NULL)
        {
            delete files[i];
            files[i] = NULL;
        }
    }
}

void decspn(int arg)
{
    PCB *pcb = (PCB *)arg;
    if (pcb->HasExited())
        pcbManager->DeallocatePCB(pcb);
    else
        pcb->parent = NULL;
}

void PCB::DeleteExitedChildrenSetParentNull()
{
    children->Mapcar(decspn);
}