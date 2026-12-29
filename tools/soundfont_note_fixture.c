/* SPDX-License-Identifier: GPL-2.0-or-later
 * Plays C:\NOTE.MID through MCI, for tools/test_soundfont_host.py. */
typedef unsigned int U;
__declspec(dllimport) U __stdcall mciSendStringA(const char *, char *, U, void *);
__declspec(dllimport) void __stdcall Sleep(U);
__declspec(dllimport) __declspec(noreturn) void __stdcall ExitProcess(U);
void start(void)
{
    U error = mciSendStringA("open c:\\note.mid type sequencer alias note", 0, 0, 0);
    if (!error) error = mciSendStringA("play note", 0, 0, 0);
    if (!error) Sleep(60000);
    ExitProcess(error);
}
