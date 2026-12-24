#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include "yolish.h"
#include "net_runtime.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>
#ifndef _WIN32
#  include <sys/stat.h>
#  include <dirent.h>
#  include <unistd.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <fcntl.h>
#  include <errno.h>
#  include <poll.h>
#  include <signal.h>
#  include <sys/wait.h>
#  include <sys/time.h>
#  define YS_SOCK_INVALID (-1)
#else
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <direct.h>
#  include <windows.h>
#  include <io.h>
  
#  define YS_SOCK_INVALID INVALID_SOCKET
#endif

#ifdef YS_WITH_TLS
#  include <openssl/ssl.h>
#  include <openssl/err.h>
#  include <openssl/x509v3.h>
#endif

#include "eval_internal.h"

#ifndef _WIN32
static int ys_split_cmd_argv(const char *cmd, char ***out_argv, char **out_buf) {
    if (!cmd || !*cmd) return -1;
    for (const char *p = cmd; *p; p++) {
        if (*p == ';' || *p == '|' || *p == '&' || *p == '`' ||
            *p == '$' || *p == '>' || *p == '<' || *p == '\n' || *p == '\r') {
            return -2;
        }
    }
    size_t len = strlen(cmd);
    char *buf = (char *)malloc(len + 1);
    if (!buf) return -1;
    int cap = 16, n = 0;
    char **av = (char **)calloc((size_t)cap, sizeof(char *));
    if (!av) { free(buf); return -1; }
    const char *s = cmd;
    char *d = buf;
    while (*s) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (n + 2 >= cap) {
            cap *= 2;
            char **nav = (char **)realloc(av, (size_t)cap * sizeof(char *));
            if (!nav) { free(av); free(buf); return -1; }
            av = nav;
        }
        av[n++] = d;
        char q = 0;
        while (*s && (q || (*s != ' ' && *s != '\t'))) {
            if (!q && (*s == '"' || *s == '\'')) { q = *s++; continue; }
            if (q && *s == q) { q = 0; s++; continue; }
            *d++ = *s++;
        }
        *d++ = 0;
        if (q) { free(av); free(buf); return -1; }
    }
    if (n == 0) { free(av); free(buf); return -1; }
    av[n] = NULL;
    *out_argv = av;
    *out_buf = buf;
    return n;
}

static int ys_exec_capture(char *const av[], YsStrBuf *sb, int *exit_code) {
    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
    if (pid == 0) {
        close(pfd[0]);
        if (sb) dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        execvp(av[0], av);
        _exit(127);
    }
    close(pfd[1]);
    if (sb) {
        char chunk[4096];
        ssize_t nr;
        while ((nr = read(pfd[0], chunk, sizeof(chunk))) > 0) {
            ys_sb_grow(sb, sb->len + (int)nr + 1);
            if (sb->data && sb->len + (int)nr < sb->cap) {
                memcpy(sb->data + sb->len, chunk, (size_t)nr);
                sb->len += (int)nr;
                sb->data[sb->len] = 0;
            }
        }
    }
    close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return 0;
}
#endif

Val ys_sys_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;
    if(strcmp_u(name,"y.fs.read")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        FILE *fp=fopen(path_v.sval,"rb");
        if(!fp){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"y.fs.read: cannot open '%.100s'",path_v.sval); return make_nil(); }
        fseek(fp,0,SEEK_END);
        long sz=ftell(fp);
        if(sz<0) sz=0;
        fseek(fp,0,SEEK_SET);
        char *buf=gc_alloc_str((int)sz+1);
        long n=(long)fread(buf,1,(size_t)sz,fp);
        if(n<0) n=0;
        buf[n]=0; fclose(fp);
        Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=(int)n;
        return r;
    }

   
    if(strcmp_u(name,"y.fs.write")==0){
        int s=(argc>2)?1:0;
        Val path_v=eval_node(args[s],env);
        Val data_v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        FILE *fp=fopen(path_v.sval,"wb");
        if(!fp){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"y.fs.write: cannot open '%.100s'",path_v.sval); return make_nil(); }
        int n=(int)fwrite(data_v.sval,1,(size_t)data_v.slen,fp);
        fclose(fp); return make_int(n);
    }

    /* y.fs.append(path, data) → int — same binary-safety fix as y.fs.write */
    if(strcmp_u(name,"y.fs.append")==0){
        int s=(argc>2)?1:0;
        Val path_v=eval_node(args[s],env);
        Val data_v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        FILE *fp=fopen(path_v.sval,"ab");
        if(!fp) return make_int(-1);
        int n=(int)fwrite(data_v.sval,1,(size_t)data_v.slen,fp);
        fclose(fp); return make_int(n);
    }

    /* y.fs.exists(path) → bool */
    if(strcmp_u(name,"y.fs.exists")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        struct stat st; return make_bool(stat(path_v.sval,&st)==0);
#else
        return make_bool(_access(path_v.sval,0)==0);
#endif
    }

    /* y.fs.list(dir) → array of strings */
    if(strcmp_u(name,"y.fs.list")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(256); result.arr_len=0;
#ifndef _WIN32
        DIR *d=opendir(path_v.sval);
        if(!d) return result;
        struct dirent *entry;
        while((entry=readdir(d))!=NULL && result.arr_len<255){
            if(strcmp(entry->d_name,".")==0||strcmp(entry->d_name,"..")==0) continue;
            result.arr_data[result.arr_len++]=make_str(entry->d_name);
        }
        closedir(d);
#else
        WIN32_FIND_DATA fd; char pattern[512];
        snprintf(pattern,sizeof(pattern),"%s\\*",path_v.sval);
        HANDLE h=FindFirstFile(pattern,&fd);
        if(h==INVALID_HANDLE_VALUE) return result;
        do {
            if(strcmp(fd.cFileName,".")==0||strcmp(fd.cFileName,"..")==0) continue;
            if(result.arr_len<255) result.arr_data[result.arr_len++]=make_str(fd.cFileName);
        } while(FindNextFile(h,&fd));
        FindClose(h);
#endif
        return result;
    }

    /* y.fs.mkdir(path) → bool */
    if(strcmp_u(name,"y.fs.mkdir")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        return make_bool(mkdir(path_v.sval,0755)==0);
#else
        return make_bool(_mkdir(path_v.sval)==0);
#endif
    }

    /* y.fs.delete(path) → bool */
    if(strcmp_u(name,"y.fs.delete")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        return make_bool(remove(path_v.sval)==0);
    }

    /* y.fs.rename(old, new) → bool */
    if(strcmp_u(name,"y.fs.rename")==0){
        int s=(argc>2)?1:0;
        Val old_v=eval_node(args[s],env);
        Val new_v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        return make_bool(rename(old_v.sval,new_v.sval)==0);
    }

    /* y.fs.size(path) → int (bytes, -1 on error) */
    if(strcmp_u(name,"y.fs.size")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        struct stat st;
        if(stat(path_v.sval,&st)!=0) return make_int(-1);
        return make_int((int64_t)st.st_size);
#else
        HANDLE h=CreateFile(path_v.sval,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(h==INVALID_HANDLE_VALUE) return make_int(-1);
        LARGE_INTEGER sz; GetFileSizeEx(h,&sz); CloseHandle(h);
        return make_int((int64_t)sz.QuadPart);
#endif
    }

    /* y.fs.is_dir(path) → bool */
    if(strcmp_u(name,"y.fs.is_dir")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        struct stat st;
        if(stat(path_v.sval,&st)!=0) return make_bool(0);
        return make_bool(S_ISDIR(st.st_mode));
#else
        DWORD attr=GetFileAttributes(path_v.sval);
        return make_bool(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY));
#endif
    }

    /* process.spawn(cmd) → string (direct execvp without shell on POSIX) */
    if(strcmp_u(name,"process.spawn")==0){
        int s=(argc>1)?1:0;
        Val cmd_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(cmd_v.type!=YS_STR) return ys_throw_msg("process.spawn: command must be a string");
#ifndef _WIN32
        char **av = NULL;
        char *buf = NULL;
        int rc = ys_split_cmd_argv(cmd_v.sval, &av, &buf);
        if (rc == -2) return ys_throw_msg("process.spawn: shell metacharacters not allowed (use process.spawn_exec)");
        if (rc < 0) return ys_throw_msg("process.spawn: invalid command");
        YsStrBuf sb; ys_sb_init(&sb);
        int code = 0;
        int ex = ys_exec_capture(av, &sb, &code);
        free(av); free(buf);
        if (ex != 0 || (code == 127 && sb.len == 0)) {
            ys_sb_free(&sb);
            return ys_throw_msg("process.spawn: execvp failed");
        }
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
#else
        FILE *pp=_popen(cmd_v.sval,"r");
        if(!pp){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"process.spawn: failed to run '%.100s'",cmd_v.sval); return make_nil(); }
        YsStrBuf sb; ys_sb_init(&sb);
        char chunk[4096]; size_t nr;
        while((nr=fread(chunk,1,sizeof(chunk),pp))>0){
            ys_sb_grow(&sb, sb.len + (int)nr + 1);
            if(sb.data && sb.len + (int)nr < sb.cap){
                memcpy(sb.data + sb.len, chunk, nr);
                sb.len += (int)nr;
                sb.data[sb.len] = 0;
            }
        }
        _pclose(pp);
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
#endif
    }

    /* process.spawn_exec(prog, args) → string (direct execvp without shell) */
    if(strcmp_u(name,"process.spawn_exec")==0){
        int s=(argc>2)?1:0;
        Val prog_v=eval_node(args[s],env);
        Val argv_v=(argc>s+1)?eval_node(args[s+1],env):make_nil();
        if(g_throwing) return make_nil();
        if(prog_v.type!=YS_STR) return ys_throw_msg("process.spawn_exec: program must be a string");
        if(argv_v.type!=YS_NIL && argv_v.type!=YS_ARR)
            return ys_throw_msg("process.spawn_exec: args must be an array of strings");
        int nargs = (argv_v.type==YS_ARR) ? argv_v.arr_len : 0;
#ifndef _WIN32
        int pfd[2];
        if(pipe(pfd)!=0) return ys_throw_msg("process.spawn_exec: pipe failed");
        char **av = (char**)calloc((size_t)(nargs+2), sizeof(char*));
        if(!av){ close(pfd[0]); close(pfd[1]); return ys_throw_msg("process.spawn_exec: oom"); }
        av[0] = prog_v.sval;
        for(int i=0;i<nargs;i++){
            if(argv_v.arr_data[i].type!=YS_STR){
                free(av); close(pfd[0]); close(pfd[1]);
                return ys_throw_msg("process.spawn_exec: every arg must be a string");
            }
            av[i+1] = argv_v.arr_data[i].sval;
        }
        pid_t pid = fork();
        if(pid < 0){
            free(av); close(pfd[0]); close(pfd[1]);
            return ys_throw_msg("process.spawn_exec: fork failed");
        }
        if(pid == 0){
            close(pfd[0]);
            dup2(pfd[1], STDOUT_FILENO);
            close(pfd[1]);
            execvp(prog_v.sval, av);
            _exit(127);
        }
        free(av);
        close(pfd[1]);
        YsStrBuf sb; ys_sb_init(&sb);
        char chunk[4096]; ssize_t nr;
        while((nr=read(pfd[0], chunk, sizeof(chunk)))>0){
            ys_sb_grow(&sb, sb.len + (int)nr + 1);
            if(sb.data && sb.len + (int)nr < sb.cap){
                memcpy(sb.data + sb.len, chunk, (size_t)nr);
                sb.len += (int)nr;
                sb.data[sb.len] = 0;
            }
        }
        close(pfd[0]);
        int st=0;
        waitpid(pid, &st, 0);
        if(WIFEXITED(st) && WEXITSTATUS(st)==127 && sb.len==0){
            ys_sb_free(&sb);
            return ys_throw_msg("process.spawn_exec: execvp failed");
        }
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
#else
        (void)nargs;
        return ys_throw_msg("process.spawn_exec: not supported on Windows");
#endif
    }

    /* process.spawn_code(cmd) → int (exit code, direct execvp on POSIX) */
    if(strcmp_u(name,"process.spawn_code")==0){
        int s=(argc>1)?1:0;
        Val cmd_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(cmd_v.type!=YS_STR) return ys_throw_msg("process.spawn_code: command must be a string");
#ifndef _WIN32
        char **av = NULL;
        char *buf = NULL;
        int rc = ys_split_cmd_argv(cmd_v.sval, &av, &buf);
        if (rc == -2) return ys_throw_msg("process.spawn_code: shell metacharacters not allowed");
        if (rc < 0) return ys_throw_msg("process.spawn_code: invalid command");
        int code = 0;
        int ex = ys_exec_capture(av, NULL, &code);
        free(av); free(buf);
        return make_int(ex == 0 ? code : -1);
#else
        int code=system(cmd_v.sval);
        return make_int(code);
#endif
    }

    /* process.env(key) → string or nil */
    if(strcmp_u(name,"process.env")==0){
        int s=(argc>1)?1:0;
        Val key_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        const char *val_ptr=getenv(key_v.sval);
        return val_ptr ? make_str(val_ptr) : make_nil();
    }

    /* process.pid() → int */
    if(strcmp_u(name,"process.pid")==0){
#ifndef _WIN32
        return make_int((int64_t)getpid());
#else
        return make_int((int64_t)GetCurrentProcessId());
#endif
    }

   
    if(strcmp_u(name,"process.fork")==0){
#ifndef _WIN32
        static int sigchld_ignored=0;
        if(!sigchld_ignored){ signal(SIGCHLD, SIG_IGN); sigchld_ignored=1; }
        pid_t pid=fork();
        if(pid<0) return make_int(-1);
        return make_int((int64_t)pid);
#else
        return make_int(-1); /* not supported on Windows */
#endif
    }

   
    if(strcmp_u(name,"process.wait")==0){
#ifndef _WIN32
        int s=(argc>1)?1:0;
        Val pv=eval_node(args[s],env); if(g_throwing) return make_nil();
        int status=0;
        pid_t r=waitpid((pid_t)val_int(pv), &status, 0);
        if(r<0) return make_int(-1);
        return make_int(WIFEXITED(status)?WEXITSTATUS(status):-1);
#else
        return make_int(-1);
#endif
    }

    /* sys.exit(code?) */
    if(strcmp_u(name,"sys.exit")==0){
        int s=(argc>1)?1:0;
        int code=argc>s?(int)val_int(eval_node(args[s],env)):0;
        exit(code);
    }

    /* sys.platform() → "linux" | "windows" | "macos" */
    if(strcmp_u(name,"sys.platform")==0){
#if defined(_WIN32)
        return make_str("windows");
#elif defined(__APPLE__)
        return make_str("macos");
#else
        return make_str("linux");
#endif
    }

    /* y.time.now() → int (milliseconds since epoch) */
    if(strcmp_u(name,"y.time.now")==0){
#ifndef _WIN32
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME,&ts);
        return make_int((int64_t)ts.tv_sec*1000 + ts.tv_nsec/1000000);
#else
        FILETIME ft; GetSystemTimeAsFileTime(&ft);
        int64_t t=((int64_t)ft.dwHighDateTime<<32)|ft.dwLowDateTime;
        /* convert from 100ns intervals since 1601 to ms since 1970 */
        return make_int(t/10000 - 11644473600000LL);
#endif
    }

    /* y.time.sleep(ms) → nil */
    if(strcmp_u(name,"y.time.sleep")==0){
        int s=(argc>1)?1:0;
        int64_t ms=val_int(eval_node(args[s],env));
        if(g_throwing) return make_nil();
#ifndef _WIN32
        { struct timespec _ts; _ts.tv_sec=ms/1000; _ts.tv_nsec=(ms%1000)*1000000L; nanosleep(&_ts,NULL); }
#else
        Sleep((DWORD)ms);
#endif
        return make_nil();
    }

    /* y.time.format(ms, fmt?) → string */
    if(strcmp_u(name,"y.time.format")==0){
        int s=(argc>1)?1:0;
        int64_t ms=val_int(eval_node(args[s],env));
        if(g_throwing) return make_nil();
        const char *fmt="%Y-%m-%d %H:%M:%S";
        if(argc>s+1){ Val fv=eval_node(args[s+1],env); if(fv.type==YS_STR) fmt=fv.sval; }
        time_t t=(time_t)(ms/1000);
        struct tm *tm_info=localtime(&t);
        static char tbuf[128];
        strftime(tbuf,sizeof(tbuf),fmt,tm_info);
        return make_str(tbuf);
    }

    /* y.time.unix() → int (seconds since epoch) */
    if(strcmp_u(name,"y.time.unix")==0){
        return make_int((int64_t)time(NULL));
    }

    /* y.env.get(key) → string or nil */
    if(strcmp_u(name,"y.env.get")==0){
        int s=(argc>1)?1:0;
        Val k=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        const char *v=(k.type==YS_STR&&k.sval)?getenv(k.sval):NULL;
        return v ? make_str(v) : make_nil();
    }

    /* y.env.get_or(key, fallback) → string */
    if(strcmp_u(name,"y.env.get_or")==0){
        int s=(argc>2)?1:0;
        Val k=eval_node(args[s],env);
        Val fallback=make_nil();
        if(argc>s+1) fallback=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        const char *v=(k.type==YS_STR&&k.sval)?getenv(k.sval):NULL;
        return (v && v[0]) ? make_str(v) : fallback;
    }

    /* y.env.set(key, val) → nil */
    if(strcmp_u(name,"y.env.set")==0){
        int s=(argc>2)?1:0;
        Val k=eval_node(args[s],env);
        Val v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        setenv(k.sval,v.sval,1);
#else
        _putenv_s(k.sval,v.sval);
#endif
        return make_nil();
    }

    /* y.env.unset(key) → nil */
    if(strcmp_u(name,"y.env.unset")==0){
        int s=(argc>1)?1:0;
        Val k=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        unsetenv(k.sval);
#else
        _putenv_s(k.sval,"");
#endif
        return make_nil();
    }

    /* y.path.join(a, b, ...) → string */
    if(strcmp_u(name,"y.path.join")==0){
        int s=(argc>1)?1:0;
        static char pb[512]; int pi=0;
        for(int i=s;i<argc&&pi<508;i++){
            Val seg=eval_node(args[i],env);
            if(g_throwing) return make_nil();
            /* add separator if needed */
            if(pi>0 && pb[pi-1]!='/' && pb[pi-1]!='\\') pb[pi++]='/';
            for(int j=0;seg.sval[j]&&pi<508;j++) pb[pi++]=seg.sval[j];
        }
        pb[pi]=0;
        return make_str(pb);
    }

    /* y.path.basename(path) → string  e.g. "/a/b/file.y" → "file.y" */
    if(strcmp_u(name,"y.path.basename")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval), last=-1;
        for(int i=0;i<len;i++) if(p.sval[i]=='/'||p.sval[i]=='\\') last=i;
        return make_str(p.sval+last+1);
    }

    /* y.path.dirname(path) → string  e.g. "/a/b/file.y" → "/a/b" */
    if(strcmp_u(name,"y.path.dirname")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval), last=-1;
        for(int i=0;i<len;i++) if(p.sval[i]=='/'||p.sval[i]=='\\') last=i;
        if(last<0) return make_str(".");
        static char db[512]; int di=0;
        for(;di<last&&di<510;di++) db[di]=p.sval[di];
        db[di]=0; return make_str(db);
    }

    /* y.path.ext(path) → string  e.g. "file.y" → ".y" */
    if(strcmp_u(name,"y.path.ext")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval), last=-1;
        for(int i=0;i<len;i++) if(p.sval[i]=='.') last=i;
        if(last<0) return make_str("");
        return make_str(p.sval+last);
    }

    /* y.path.stem(path) → string  e.g. "file.y" → "file" */
    if(strcmp_u(name,"y.path.stem")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval);
        int last_slash=-1, last_dot=-1;
        for(int i=0;i<len;i++){
            if(p.sval[i]=='/'||p.sval[i]=='\\') last_slash=i;
            if(p.sval[i]=='.') last_dot=i;
        }
        int start=last_slash+1;
        int end=(last_dot>start)?last_dot:len;
        static char stb[256]; int si=0;
        for(int i=start;i<end&&si<254;i++) stb[si++]=p.sval[i];
        stb[si]=0; return make_str(stb);
    }

    /* y.path.abs(path) - string */
    if(strcmp_u(name,"y.path.abs")==0){
        int sv=(argc>1)?1:0;
        Val pv=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        static char absbuf[1024];
#ifndef _WIN32
        /* already absolute */
        if((unsigned char)pv.sval[0]==47u){
            snprintf(absbuf,sizeof(absbuf),"%.1000s",pv.sval);
            return make_str(absbuf);
        }
        /* "." -> cwd */
        { char cwd[512];
          if(getcwd(cwd,sizeof(cwd))){
            if(pv.sval[0]=='.'&&pv.sval[1]==0){ return make_str(cwd); }
            snprintf(absbuf,sizeof(absbuf),"%.400s/%.500s",cwd,pv.sval);
            return make_str(absbuf);
          }
        }
#else
        if(GetFullPathName(pv.sval,1024,absbuf,NULL)) return make_str(absbuf);
#endif
        return pv;
    }

    {
        int handled = 0;
        Val r = ys_json_builtin(name, args, argc, env, &handled);
        if (handled) return r;
    }

    /* y.module.loaded() → array of imported module names */
    if(strcmp_u(name,"y.module.loaded")==0){
        /* import cache is maintained in eval_node ND_IMPORT;
           this returns a read-only snapshot as an array of strings */
        extern char g_imported_modules[64][512];
        extern int  g_nimported;
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(g_nimported+1); result.arr_len=g_nimported;
        for(int i=0;i<g_nimported;i++) result.arr_data[i]=make_str(g_imported_modules[i]);
        return result;
    }
   

    /* assert(cond, msg?) — throws if cond is false */
    if(strcmp_u(name,"assert")==0){
        int sv=0; /* no receiver arg */
        Val cond=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(!val_bool(cond)){
            char em[256]="assertion failed";
            if(argc>sv+1){
                Val mv=eval_node(args[sv+1],env);
                if(!g_throwing&&mv.type==YS_STR)
                    snprintf(em,sizeof(em),"assertion failed: %.200s",mv.sval);
            }
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"%s",em);
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_eq(a, b, msg?) — throws if a != b */
    if(strcmp_u(name,"assert_eq")==0){
        int sv=0; /* no receiver arg */
        Val a=eval_node(args[sv],env);
        Val b=eval_node(args[sv+1],env);
        if(g_throwing) return make_nil();
        int eq=ys_vals_equal(a,b);
        if(!eq){
            char em[512];
            /* format expected vs got */
            char sa[64]={0}, sb[64]={0};
            if(a.type==YS_INT){char t[32];int_to_str(a.ival,t);for(int i=0;t[i]&&i<62;i++)sa[i]=t[i];}
            else if(a.type==YS_STR){for(int i=0;a.sval[i]&&i<62;i++)sa[i]=a.sval[i];}
            else if(a.type==YS_BOOL){sa[0]=a.bval?'t':'f';}
            if(b.type==YS_INT){char t[32];int_to_str(b.ival,t);for(int i=0;t[i]&&i<62;i++)sb[i]=t[i];}
            else if(b.type==YS_STR){for(int i=0;b.sval[i]&&i<62;i++)sb[i]=b.sval[i];}
            else if(b.type==YS_BOOL){sb[0]=b.bval?'t':'f';}
            snprintf(em,sizeof(em),"assert_eq failed: expected [%s], got [%s]",sb,sa);
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"%s",em);
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_neq(a, b, msg?) */
    if(strcmp_u(name,"assert_neq")==0){
        int sv=0;
        Val a=eval_node(args[sv],env);
        Val b=eval_node(args[sv+1],env);
        if(g_throwing) return make_nil();
        int eq=(a.type==b.type);
        if(eq){
            if(a.type==YS_INT)  eq=(a.ival==b.ival);
            else if(a.type==YS_STR) eq=(strcmp_u(a.sval,b.sval)==0);
            else if(a.type==YS_BOOL) eq=(a.bval==b.bval);
        }
        if(eq){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_neq failed: values are equal");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_nil(v) */
    if(strcmp_u(name,"assert_nil")==0){
        int sv=0;
        Val v=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(v.type!=YS_NIL){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_nil failed: value is not nil");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_true(v) / assert_false(v) */
    if(strcmp_u(name,"assert_true")==0){
        int sv=0;
        Val v=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(!val_bool(v)){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_true failed");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    if(strcmp_u(name,"assert_false")==0){
        int sv=0;
        Val v=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(val_bool(v)){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_false failed");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

   

    /* gc.collect() → nil  — force a full GC cycle */
    if(strcmp_u(name,"gc.collect")==0){
        gc_collect();
        return make_nil();
    }

    /* gc.stats() → struct { alloc, freed, live, threshold, cycle } */
    if(strcmp_u(name,"gc.stats")==0){
        Val r=make_nil(); r.type=YS_STRUCT;
        snprintf(r.struct_name,sizeof(r.struct_name),"%s","GCStats");
        r.field_count=5;
        r.field_vals  = alloc_fld(5);
        r.field_names = alloc_nm(5);
        /* count live (non-freed) GC nodes */
        int live=0; GCNode *gn=gc_head; while(gn){live++;gn=gn->next;}
        r.field_vals[0]=make_int(gc_total_alloc);
        r.field_vals[1]=make_int(gc_total_freed);
        r.field_vals[2]=make_int((int64_t)live);
        r.field_vals[3]=make_int(gc_threshold);
        r.field_vals[4]=make_int(gc_current_cycle);
        snprintf(r.field_names[0],32,"%s","alloc");
        snprintf(r.field_names[1],32,"%s","freed");
        snprintf(r.field_names[2],32,"%s","live");
        snprintf(r.field_names[3],32,"%s","threshold");
        snprintf(r.field_names[4],32,"%s","cycle");
        return r;
    }

    *handled = 0;
    return make_nil();
}
