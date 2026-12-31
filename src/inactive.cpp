#include <windows.h>
// Keeps the runner's observer slot inactive while the channel hook is loaded.
BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
