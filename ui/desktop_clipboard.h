/* SPDX-License-Identifier: MIT
 * Text transfers between the editor and other Wayland clients via wl-clipboard.
 * Pending data lives in an anonymous file. The renderer never waits for a source.
 */
#ifndef MAINLINE_DESKTOP_CLIPBOARD_H
#define MAINLINE_DESKTOP_CLIPBOARD_H
static struct {
    pid_t pid;
    int fd;
    bool paste, abandoned;
    uint64_t deadline;
    size_t cursor;
    char original[TEXT_LIMIT+1];
} clipboard = {.fd=-1};

static bool clipboard_utf8(const char *text, size_t length) {
    if (memchr(text, 0, length)) return false;
    const char *end = text + length;
    while (text < end) {
        const char *start = text;
        uint32_t cp = utf8_next(&text);
        if (cp == 0xfffd && (text-start != 3 || memcmp(start,"\xef\xbf\xbd",3))) return false;
    }
    return true;
}

static void clipboard_reset(void) {
    if (clipboard.fd >= 0) close(clipboard.fd);
    clipboard.fd = -1;
    clipboard.pid = 0;
    clipboard.original[0] = 0;
    clipboard.abandoned = false;
}

static void clipboard_start(App *a, bool paste) {
    if (clipboard.pid) {toast(a,"Clipboard transfer in progress"); return;}
    if (a->screen != FILE_EDIT && (paste || a->screen != FILE_TEXT)) return;
    if (paste && a->fs_truncated) return;
    int fd = memfd_create("mainline-clipboard", MFD_CLOEXEC);
    if (fd < 0) {toast(a,"Clipboard unavailable"); return;}
    if (!paste && (write(fd,a->fs_text,a->fs_length)!=(ssize_t)a->fs_length || lseek(fd,0,SEEK_SET)<0)) {
        close(fd); toast(a,"Could not copy text"); return;
    }
    pid_t child = fork();
    if (!child) {
        if (dup2(fd,paste?STDOUT_FILENO:STDIN_FILENO)<0) _exit(126);
        (void)close_range(3,~0u,0);
        if (paste) {
            struct rlimit max_size={TEXT_LIMIT+1,TEXT_LIMIT+1};
            if (setrlimit(RLIMIT_FSIZE,&max_size)<0) _exit(126);
            execlp("wl-paste","wl-paste","--no-newline","--type","text",(char*)NULL);
        } else execlp("wl-copy","wl-copy","--type","text/plain;charset=utf-8",(char*)NULL);
        _exit(127);
    }
    if (child<0) {close(fd); toast(a,"Clipboard unavailable"); return;}
    clipboard.pid=child; clipboard.fd=fd; clipboard.paste=paste;
    clipboard.deadline=milliseconds()+5000; clipboard.cursor=a->fs_cursor;
    if (paste) copy(clipboard.original,sizeof(clipboard.original),a->fs_text);
}

static void clipboard_tick(App *a) {
    if (!clipboard.pid) return;
    int status=0;
    pid_t ended=waitpid(clipboard.pid,&status,WNOHANG);
    if (!ended) {
        if (milliseconds()>clipboard.deadline) (void)kill(clipboard.pid,SIGKILL);
        return;
    }
    if (ended<0 && errno==EINTR) return;
    if (ended<0 || !WIFEXITED(status) || WEXITSTATUS(status)) {
        toast(a,"Clipboard text unavailable");
    } else if (!clipboard.paste) {
        toast(a,"Text copied");
    } else if (!clipboard.abandoned && a->screen==FILE_EDIT && a->fs_cursor==clipboard.cursor &&
               !strcmp(a->fs_text,clipboard.original)) {
        char text[TEXT_LIMIT+2];
        ssize_t used=pread(clipboard.fd,text,sizeof(text)-1,0);
        if (used<0 || (size_t)used>TEXT_LIMIT-a->fs_length) toast(a,"Clipboard text exceeds editor limit");
        else {
            text[used]=0;
            if (!clipboard_utf8(text,(size_t)used)) toast(a,"Clipboard text is not UTF-8");
            else if (used) {
                size_t at=a->fs_cursor;
                memmove(a->fs_text+at+used,a->fs_text+at,a->fs_length-at+1);
                memcpy(a->fs_text+at,text,(size_t)used);
                a->fs_cursor+=(size_t)used; a->fs_length+=(size_t)used;
                a->fs_dirty=a->fs_caret_follow=a->dirty=true;
            }
        }
    }
    clipboard_reset();
}

static void clipboard_leave_editor(void) {if (clipboard.pid && clipboard.paste) clipboard.abandoned=true;}
static void clipboard_stop(void) {desktop_stop_child(clipboard.pid); clipboard_reset();}
#endif
