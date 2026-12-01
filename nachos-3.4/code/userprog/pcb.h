#ifndef PCB_H
#define PCB_H

#include "list.h"
#include "pcbmanager.h"

#define MaxOpenFiles 16

class OpenFile;
class Thread;
class PCBManager;
extern PCBManager *pcbManager;

class PCB
{

public:
    PCB(int id);
    ~PCB();
    int pid;
    PCB *parent;
    Thread *thread;
    int exitStatus;
    bool exited;
    OpenFile *files[MaxOpenFiles]; // slots 0 and 1 are null, reserved for the console

    void AddChild(PCB *pcb);
    int RemoveChild(PCB *pcb);
    bool HasExited();
    void DeleteExitedChildrenSetParentNull();

    // filesystem methods
    int AddFile(OpenFile *f);  // returns fd 2..15 or -1 if full
    OpenFile *GetFile(int fd); // NULL if fd is out of range or not open
    int RemoveFile(int fd);    // 0 on success, -1 if invalid
    void CloseAllFiles();      // used by Exit and Kill

private:
    List *children;
};

#endif // PCB_H