/*
 *  k98icab - SETUPAPI: files that an INF's [SourceDisksNames] puts into a cabinet (the tag file field names it). The file
 *  queue is committed with a callback that logs every notification and hands it to the default one. Output k98icab.log in
 *  the current directory; works in C:\K98ICAB.
 *
 *  This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public
 *  License as published by the Free Software Foundation; version 2 of the License.
 *
 *  build: i686-w64-mingw32-gcc -Os -march=i486 k98icab.c -o K98ICAB.EXE -lsetupapi -luser32
 */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
/* a cabinet without compression: one.txt, two.txt, ro.txt (read-only), both.txt, extra.txt, in.cab (a
 * cabinet itself), src5.txt */
static const unsigned char CAB[405] = {77,83,67,70,0,0,0,0,149,1,0,0,0,0,0,0,44,0,0,0,0,0,0,0,3,1,1,0,7,0,0,0,77,0,0,0,214,0,0,0,1,0,0,0,12,0,0,0,0,0,0,0,0,0,177,46,64,100,32,0,111,110,101,46,116,120,116,0,20,0,0,0,12,0,0,0,0,0,177,46,64,100,32,0,116,119,111,46,116,120,116,0,11,0,0,0,32,0,0,0,0,0,177,46,64,100,33,0,114,111,46,116,120,116,0,30,0,0,0,43,0,0,0,0,0,177,46,64,100,32,0,98,111,116,104,46,116,120,116,0,7,0,0,0,73,0,0,0,0,0,177,46,64,100,32,0,101,120,116,114,97,46,116,120,116,0,90,0,0,0,80,0,0,0,0,0,177,46,64,100,32,0,105,110,46,99,97,98,0,13,0,0,0,170,0,0,0,0,0,177,46,64,100,32,0,115,114,99,53,46,116,120,116,0,0,0,0,0,183,0,183,0,111,110,101,32,105,110,32,99,97,98,13,10,116,119,111,32,105,110,32,99,97,98,44,32,108,111,110,103,101,114,13,10,114,101,97,100,45,111,110,108,121,13,10,98,111,116,104,58,32,116,104,101,32,111,110,101,32,105,110,32,116,104,101,32,99,97,98,105,110,101,116,13,10,101,120,116,114,97,13,10,77,83,67,70,0,0,0,0,90,0,0,0,0,0,0,0,44,0,0,0,0,0,0,0,3,1,1,0,1,0,0,0,77,0,0,0,70,0,0,0,1,0,0,0,12,0,0,0,0,0,0,0,0,0,177,46,64,100,32,0,105,110,110,101,114,46,116,120,116,0,0,0,0,0,12,0,12,0,105,110,110,101,114,32,102,105,108,101,13,10,114,101,110,97,109,101,100,32,111,110,101,13,10};
#define D "C:\\K98ICAB"
static FILE *g;
static void put(const char *n, const void *p, int l) { char f[200]; FILE *h; sprintf(f, D "\\SRC\\%s", n); h = fopen(f, "wb"); if (h) { fwrite(p, 1, l, h); fclose(h); } }
static const char *nn(UINT n)
{
	static const char *const t[] = { "?", "STARTQUEUE", "ENDQUEUE", "STARTSUBQUEUE", "ENDSUBQUEUE", "STARTDELETE", "ENDDELETE", "DELETEERROR",
		"STARTRENAME", "ENDRENAME", "RENAMEERROR", "STARTCOPY", "ENDCOPY", "COPYERROR", "NEEDMEDIA", "QUEUESCAN", "CABINETINFO", "FILEINCABINET", "NEEDNEWCABINET", "FILEEXTRACTED", "FILEOPDELAYED" };
	static char b[20]; if (n < 21) return t[n]; sprintf(b, "%x", n); return b;
}
/* a file that is not in the cabinet: 98 SE asks for the medium again and again while the answer is "there" */
static int asked, answer;
static UINT CALLBACK cb(PVOID ctx, UINT n, UINT_PTR a, UINT_PTR b)
{
	UINT r;
	if (n == SPFILENOTIFY_NEEDMEDIA) { SOURCE_MEDIA_A *m = (SOURCE_MEDIA_A *) a; fprintf(g, "  %s tag %s desc %s path %s file %s flags %lx\n", nn(n), m->Tagfile ? m->Tagfile : "NULL", m->Description ? m->Description : "NULL", m->SourcePath, m->SourceFile, m->Flags); r = ++asked > 3 ? answer : FILEOP_DOIT; }
	else if (n >= 5 && n <= 13) { FILEPATHS_A *f = (FILEPATHS_A *) a; fprintf(g, "  %s %s <- %s err %u flags %x p2 %x\n", nn(n), f->Target, f->Source ? f->Source : "NULL", f->Win32Error, f->Flags, n == SPFILENOTIFY_COPYERROR ? 0 : (UINT) b); r = n == SPFILENOTIFY_COPYERROR ? FILEOP_SKIP : FILEOP_DOIT; }
	else { fprintf(g, "  %s %x %x\n", nn(n), n > 4 ? 0 : (UINT) a, n > 4 ? 0 : (UINT) b); r = n == 1 || n == 3 ? TRUE : FILEOP_DOIT; }
	return r;
}
static void show(const char *n) { char f[200], t[100]; FILE *h; int l; WIN32_FIND_DATAA w; HANDLE k; FILETIME z; SYSTEMTIME s;
	sprintf(f, D "\\DST\\%s", n); k = FindFirstFileA(f, &w); if (k == INVALID_HANDLE_VALUE) { fprintf(g, "  %s: not there\n", n); return; } FindClose(k);
	FileTimeToLocalFileTime(&w.ftLastWriteTime, &z); FileTimeToSystemTime(&z, &s); h = fopen(f, "rb"); l = fread(t, 1, 99, h); fclose(h); while (l && t[l - 1] < 32) l--; t[l] = 0;
	fprintf(g, "  %s: \"%s\" attr %lx %s\n", n, t, w.dwFileAttributes, s.wYear == 2003 ? "date of the cabinet" : "other date"); }
static void run(const char *title, const char *tag, const char *copy, const char *sdf, int plain, int sub)
{
	char inf[2000]; HINF h; HSPFILEQ q; UINT e; BOOL r; int i; char c[200]; static const char *const all[] = { "one.txt", "two.txt", "both.txt", "none.txt", "five.txt" };
	fprintf(g, "[%s]\n", title); asked = 0;
	for (i = 0; i < 5; i++) { sprintf(c, D "\\DST\\%s", all[i]); DeleteFileA(c); sprintf(c, D "\\SRC\\%s", all[i]); DeleteFileA(c); }
	DeleteFileA(D "\\SRC\\PACK.CAB"); DeleteFileA(D "\\SRC\\SUB\\PACK.CAB");
	put(sub ? "SUB\\PACK.CAB" : "PACK.CAB", CAB, sizeof(CAB)); if (plain) put("both.txt", "both: the plain file\r\n", 22);
	sprintf(inf, "[Version]\r\nSignature=\"$Chicago$\"\r\n[SourceDisksNames]\r\n55=\"Disk A\",%s,0%s\r\n[SourceDisksFiles]\r\n%s[DestinationDirs]\r\nDefaultDestDir=-1,\"" D "\\DST\"\r\n[I]\r\nCopyFiles=C\r\n[C]\r\n%s", tag, sub ? ",\\SUB" : "", sdf, copy);
	put("T.INF", inf, strlen(inf));
	h = SetupOpenInfFileA(D "\\SRC\\T.INF", NULL, INF_STYLE_WIN4, &e); if (h == INVALID_HANDLE_VALUE) { fprintf(g, "  open %lu\n", GetLastError()); return; }
	q = SetupOpenFileQueue(); r = SetupInstallFilesFromInfSectionA(h, NULL, q, "I", D "\\SRC", 0); fprintf(g, "  queued %d\n", r);
	SetLastError(0xDEAD); r = SetupCommitFileQueueA(NULL, q, cb, NULL); fprintf(g, "  commit %d err %lu\n", r, GetLastError());
	SetupCloseFileQueue(q); SetupCloseInfFile(h);
	for (i = 0; i < 5; i++) show(all[i]);
	fflush(g);
}
int main(void)
{
	g = fopen("k98icab.log", "w"); CreateDirectoryA(D, NULL); CreateDirectoryA(D "\\SRC", NULL); CreateDirectoryA(D "\\SRC\\SUB", NULL); CreateDirectoryA(D "\\DST", NULL);
	answer = FILEOP_SKIP;
	run("two files, cabinet order", "\"PACK.CAB\"", "one.txt\r\ntwo.txt\r\n", "one.txt=55\r\ntwo.txt=55\r\n", 0, 0);
	run("other order than in the cabinet", "\"PACK.CAB\"", "two.txt\r\none.txt\r\n", "one.txt=55\r\ntwo.txt=55\r\n", 0, 0);
	run("no quotes, small letters, Jet's flags", "pack.cab", "one.txt,,,96\r\n", "one.txt=55\r\n", 0, 0);
	run("a plain file beside the cabinet", "\"PACK.CAB\"", "both.txt\r\none.txt\r\n", "one.txt=55\r\nboth.txt=55\r\n", 1, 0);
	run("a cabinet file, then a plain one", "\"PACK.CAB\"", "one.txt\r\nboth.txt\r\ntwo.txt\r\n", "one.txt=55\r\nboth.txt=55\r\ntwo.txt=55\r\n", 1, 0);
	run("a file that is not in the cabinet", "\"PACK.CAB\"", "one.txt\r\nnone.txt\r\ntwo.txt\r\n", "one.txt=55\r\nnone.txt=55\r\ntwo.txt=55\r\n", 0, 0);
	answer = FILEOP_ABORT;
	run("the same, the medium refused at last", "\"PACK.CAB\"", "one.txt\r\nnone.txt\r\ntwo.txt\r\n", "one.txt=55\r\nnone.txt=55\r\ntwo.txt=55\r\n", 0, 0);
	run("another name for the target", "\"PACK.CAB\"", "five.txt,src5.txt\r\n", "src5.txt=55\r\n", 0, 0);
	run("the disk's path", "\"PACK.CAB\"", "one.txt\r\n", "one.txt=55\r\n", 0, 1);
	run("the cabinet is missing", "\"NOPACK.CAB\"", "one.txt\r\n", "one.txt=55\r\n", 0, 0);
	run("one source, two targets", "\"PACK.CAB\"", "one.txt\r\nfive.txt,one.txt\r\n", "one.txt=55\r\n", 0, 0);
	run("a read-only file, the queue in the other order", "\"PACK.CAB\"", "five.txt,src5.txt\r\ntwo.txt,ro.txt\r\none.txt\r\n", "one.txt=55\r\nro.txt=55\r\nsrc5.txt=55\r\n", 0, 0);
	SetFileAttributesA(D "\\DST\\two.txt", FILE_ATTRIBUTE_NORMAL);
	run("a cabinet inside the cabinet", "\"PACK.CAB\"", "five.txt,in.cab\r\none.txt\r\n", "one.txt=55\r\nin.cab=55\r\n", 0, 0);
	answer = FILEOP_SKIP;
	run("the file has a folder, the cabinet is in the root", "\"PACK.CAB\"", "one.txt\r\n", "one.txt=55,\\SUB\r\n", 0, 0);
	run("one file has a folder, one has none", "\"PACK.CAB\"", "one.txt\r\ntwo.txt\r\n", "one.txt=55,\\SUB\r\ntwo.txt=55\r\n", 0, 0);
	fclose(g); return 0;
}
