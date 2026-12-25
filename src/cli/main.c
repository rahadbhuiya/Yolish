#include "yolish.h"
#include "vm.h"
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define chdir _chdir
#else
#include <unistd.h>
#endif
#include <string.h>
#include <stdio.h>

/* Read a whole file (no fixed 1 MiB buffer: large sources used to be truncated silently). */
static char *ys_read_file(const char *path, int *out_len){
    FILE *f=fopen(path,"rb");
    if(!f) return NULL;
    size_t cap=65536, len=0;
    char *buf=(char*)malloc(cap);
    if(!buf){ fclose(f); return NULL; }
    for(;;){
        if(len+32768+1>cap){
            if(cap>((size_t)512<<20)){ break; }
            cap*=2; char *nb=(char*)realloc(buf,cap);
            if(!nb){ free(buf); fclose(f); return NULL; }
            buf=nb;
        }
        size_t r=fread(buf+len,1,cap-len-1,f);
        if(r==0) break;
        len+=r;
    }
    fclose(f);
    buf[len]=0;
    if(out_len) *out_len=(int)len;
    /* The AST may keep pointing into the source for the whole run, so it is never freed;
       keep it reachable so leak checkers see "owned for the process lifetime", not a leak. */
    { static char *volatile keep[16]; static int nkeep; if(nkeep<16) keep[nkeep++]=buf; (void)keep; }
    return buf;
}

/* After a run: report an error nobody caught (it used to vanish with exit status 0). */
static int ys_finish(const char *file){
    if(g_throwing){
        fflush(stdout);
        fprintf(stderr,"%s: uncaught error: %s\n",file?file:"[ys]",g_throw_msg);
        return 1;
    }
    return 0;
}
char g_src_dir[512]={0};
extern char g_src_file[512];
extern char g_imported_modules[64][512];
extern int  g_nimported;
extern int  g_assert_count;

void ys_format(const char *src, int len);
int  ys_check(Node *prog, const char *filename);

/*  REPL */

static void run_repl(void){
    fprintf(stdout,"  Yolish v2.48 (Exploidus Runtime)\n");
    fprintf(stdout,"  Type \"help\" or \"exit\" to quit.\n\n");

    Env *env=env_new(NULL);
    static char line[8192];

    while(1){
        fprintf(stdout,"ys> ");
        fflush(stdout);

        if(!fgets(line,sizeof(line),stdin)) break;
        int ln=0; while(line[ln]&&line[ln]!='\n')ln++;
        line[ln]=0;
        if(ln==0) continue;
        if(strcmp(line,"exit")==0) break;
        if(strcmp(line,"help")==0){
            fprintf(stdout,"Commands: exit\n");
            fprintf(stdout,"Docs   : https://github.com/rahadbhuiya/Yolish\n\n");
            continue;
        }
        Lexer l; lex_init(&l,line,ln);
        ys_parse_error_reset();
        Node *prog=parse_program(&l);
        if(ys_parse_error_count()>0) continue;
        g_throwing=0;
        Val result=eval_program(prog,env);
        if(g_throwing){ fprintf(stderr,"error: %s\n",g_throw_msg); g_throwing=0; continue; }
        if(result.type!=0){ ys_print_val(result); fprintf(stdout,"\n"); }
        fflush(stdout);
    }
    fprintf(stdout,"\nBye!\n");
}

/*  ys test <file.y> */

static int run_tests(const char *tfile) {
    int tlen=0; char *tsrc=ys_read_file(tfile,&tlen);
    if(!tsrc){ fprintf(stderr,"ys test: cannot open '%s'\n",tfile); return 1; }

    strncpy(g_src_file,tfile,511); g_src_file[511]=0;
    {   int last=-1,fl=(int)strlen(tfile);
        for(int i=0;i<fl;i++) if(tfile[i]=='/'||tfile[i]=='\\') last=i;
        if(last>=0){ strncpy(g_src_dir,tfile,last); g_src_dir[last]=0; }
        if(chdir(g_src_dir[0]?g_src_dir:".")){ }
        g_src_dir[0]=0;
    }

    Lexer l; lex_init(&l,tsrc,tlen);
    Node *prog=parse_program(&l);
    if(ys_parse_error_count()>0){ fprintf(stderr,"%s: %d syntax error(s); tests not run\n",tfile,ys_parse_error_count()); return 2; }
    Env *env=env_new(NULL);

    /* pass 1: run non-test setup code */
    for(int i=0;i<prog->stmtc;i++){
        if(prog->stmts[i]->kind!=ND_TEST) eval_node(prog->stmts[i],env);
    }

    int passed=0, failed=0;
    printf("\nRunning tests in %s\n\n",tfile);

    /* pass 2: run test blocks */
    for(int i=0;i<prog->stmtc;i++){
        Node *stmt=prog->stmts[i];
        if(stmt->kind!=ND_TEST) continue;
        g_assert_count=0; g_throwing=0;
        eval_block(stmt->body,env);
        if(g_throwing){
            printf("  FAIL  %s\n    %s\n",stmt->sval,g_throw_msg);
            g_throwing=0; failed++;
        } else {
            printf("  PASS  %s (%d assertion%s)\n",
                   stmt->sval, g_assert_count, g_assert_count==1?"":"s");
            passed++;
        }
    }
    printf("\n%d passed, %d failed\n\n",passed,failed);
    return (failed>0)?1:0;
}

/*  ys fmt <file.y> */

static int run_fmt(const char *ffile) {
    int flen=0; char *fsrc=ys_read_file(ffile,&flen);
    if(!fsrc){ fprintf(stderr,"ys fmt: cannot open '%s'\n",ffile); return 1; }
    ys_format(fsrc,flen);
    return 0;
}

/*  ys check <file.y> */

static int run_check(const char *cfile) {
    int clen=0; char *csrc=ys_read_file(cfile,&clen);
    if(!csrc){ fprintf(stderr,"ys check: cannot open '%s'\n",cfile); return 1; }
    strncpy(g_src_file,cfile,511); g_src_file[511]=0;
    Lexer l; lex_init(&l,csrc,clen);
    Node *prog=parse_program(&l);
    if(ys_parse_error_count()>0){ fprintf(stderr,"%s: %d syntax error(s)\n",cfile,ys_parse_error_count()); return 1; }
    int errs=ys_check(prog,cfile);
    return (errs>0)?1:0;
}

static int run_vm(const char *vfile) {
    int vlen=0; char *vsrc=ys_read_file(vfile,&vlen);
    if(!vsrc){ fprintf(stderr,"ys vm: cannot open '%s'\n",vfile); return 1; }

    strncpy(g_src_file,vfile,511); g_src_file[511]=0;
    {   int last=-1,fl=(int)strlen(vfile);
        for(int i=0;i<fl;i++) if(vfile[i]=='/'||vfile[i]=='\\') last=i;
        if(last>=0){ strncpy(g_src_dir,vfile,last); g_src_dir[last]=0; }
        if(chdir(g_src_dir[0]?g_src_dir:".")){ }
        g_src_dir[0]=0;
    }

    Lexer l; lex_init(&l,vsrc,vlen);
    Node *prog=parse_program(&l);
    if(ys_parse_error_count()>0){ fprintf(stderr,"%s: %d syntax error(s); not running\n",vfile,ys_parse_error_count()); return 2; }

    VMResult r=vm_interpret(prog);
    if(r==VM_COMPILE_ERROR){
        fprintf(stderr,"ys vm: this program uses a construct the v2.0 bytecode\n"
                        "       compiler doesn't support yet — falling back to\n"
                        "       the standard interpreter.\n\n");
        Env *env=env_new(NULL);
        eval_program(prog,env);
        return ys_finish(vfile);
    }
    return (r==VM_RUNTIME_ERROR)?1:0;
}

/*  ys.toml project manifest (init / build / run) */

static int parse_ys_toml(char *name_out, size_t ncap, char *entry_out, size_t ecap, char *backend_out, size_t bcap) {
    int tlen = 0;
    char *txt = ys_read_file("ys.toml", &tlen);
    if (!txt) {
        fprintf(stderr, "ys: ys.toml not found in current directory (run 'ys init' first)\n");
        return -1;
    }
    snprintf(name_out, ncap, "app");
    snprintf(entry_out, ecap, "main.y");
    snprintf(backend_out, bcap, "c");
    char *line = txt;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        while (*line == ' ' || *line == '\t') line++;
        if (*line && *line != '#' && *line != '[') {
            char *eq = strchr(line, '=');
            if (eq) {
                *eq = 0;
                char *k = line;
                char *v = eq + 1;
                size_t kl = strlen(k);
                while (kl > 0 && (k[kl - 1] == ' ' || k[kl - 1] == '\t')) k[--kl] = 0;
                while (*v == ' ' || *v == '\t' || *v == '"') v++;
                size_t vl = strlen(v);
                while (vl > 0 && (v[vl - 1] == '\r' || v[vl - 1] == ' ' || v[vl - 1] == '\t' || v[vl - 1] == '"')) v[--vl] = 0;
                if (strcmp(k, "name") == 0 && v[0]) snprintf(name_out, ncap, "%s", v);
                else if (strcmp(k, "entry") == 0 && v[0]) snprintf(entry_out, ecap, "%s", v);
                else if (strcmp(k, "backend") == 0 && v[0]) snprintf(backend_out, bcap, "%s", v);
            }
        }
        line = nl ? (nl + 1) : NULL;
    }
    free(txt);
    return 0;
}

static int run_init(const char *proj_name) {
    const char *name = (proj_name && proj_name[0]) ? proj_name : "my_app";
    FILE *tf = fopen("ys.toml", "rb");
    if (tf) {
        fclose(tf);
        fprintf(stderr, "ys init: ys.toml already exists\n");
        return 1;
    }
    tf = fopen("ys.toml", "wb");
    if (!tf) { fprintf(stderr, "ys init: cannot create ys.toml\n"); return 1; }
    fprintf(tf, "[package]\nname = \"%s\"\nversion = \"0.1.0\"\nentry = \"main.y\"\nbackend = \"c\"\n\n[dependencies]\n", name);
    fclose(tf);
    FILE *mf = fopen("main.y", "rb");
    if (!mf) {
        mf = fopen("main.y", "wb");
        if (mf) {
            fprintf(mf, "fn main() {\n    y.println(\"Hello from %s!\")\n}\n", name);
            fclose(mf);
        }
    } else {
        fclose(mf);
    }
    printf("Initialized Yolish project '%s' (ys.toml, main.y)\n", name);
    return 0;
}

/*  Usage */

static void usage(void){
    fprintf(stderr,
        "Usage:\n"
        "  ys                         start REPL\n"
        "  ys <file.y>                interpret file\n"
        "  ys init [name]             create ys.toml and main.y\n"
        "  ys build                   build project defined in ys.toml\n"
        "  ys run                     run project defined in ys.toml\n"
        "  ys -c <file.y>             compile to native binary\n"
        "  ys -c --backend c <file.y> compile via C11 backend (-O2)\n"
        "  ys -c <file.y> -o <out>    compile with custom output name\n"
        "  ys -c <file.y> --target <t> compile for linux|windows|macos|exploidus\n"
        "  ys test <file.y>           run test blocks\n"
        "  ys fmt  <file.y>           format source (prints to stdout)\n"
        "  ys check <file.y>          static check without running\n"
        "  ys vm <file.y>             run via the bytecode VM (experimental, v2.0)\n"
        "  ys --help                  show this help\n");
}

/*  main */

static int ys_real_main(int argc,char **argv){

    /* global flags (anywhere on the command line): --sandbox, --grant cap[,cap...] */
    for(int i=1;i<argc;){
        int k=0;
        if(strcmp(argv[i],"--sandbox")==0) { g_sandbox=1; k=1; }
        else if(strcmp(argv[i],"--grant")==0 && i+1<argc){
            char tmp[512]; snprintf(tmp,sizeof(tmp),"%s",argv[i+1]);
            for(char *tok=strtok(tmp,","); tok; tok=strtok(NULL,",")) ys_cap_grant(tok);
            k=2;
        }
        if(k){ memmove(&argv[i],&argv[i+k],(size_t)(argc-i-k+1)*sizeof(char*)); argc-=k; }
        else i++;
    }

    /* no args → REPL */
    if(argc==1){ run_repl(); return 0; }

    /* subcommands: init / build / run / test / fmt / check / vm */
    if(argc>=2){
        if(strcmp(argv[1],"init")==0){
            return run_init(argc >= 3 ? argv[2] : "my_app");
        }
        if(strcmp(argv[1],"build")==0){
            char pname[128], entry[256], backend[32];
            if(parse_ys_toml(pname,sizeof(pname),entry,sizeof(entry),backend,sizeof(backend))!=0) return 1;
            if(strcmp(backend,"c")==0){
                char *bargv[] = { argv[0], "-c", "--backend", "c", entry, "-o", pname, NULL };
                return ys_real_main(7, bargv);
            }
            char *bargv[] = { argv[0], "-c", entry, "-o", pname, NULL };
            return ys_real_main(5, bargv);
        }
        if(strcmp(argv[1],"run")==0){
            char pname[128], entry[256], backend[32];
            if(parse_ys_toml(pname,sizeof(pname),entry,sizeof(entry),backend,sizeof(backend))!=0) return 1;
            char *rargv[] = { argv[0], entry, NULL };
            return ys_real_main(2, rargv);
        }
        if(strcmp(argv[1],"test")==0){
            if(argc<3){ fprintf(stderr,"Usage: ys test <file.y>\n"); return 1; }
            return run_tests(argv[2]);
        }
        if(strcmp(argv[1],"fmt")==0){
            if(argc<3){ fprintf(stderr,"Usage: ys fmt <file.y>\n"); return 1; }
            return run_fmt(argv[2]);
        }
        if(strcmp(argv[1],"check")==0){
            if(argc<3){ fprintf(stderr,"Usage: ys check <file.y>\n"); return 1; }
            return run_check(argv[2]);
        }
        if(strcmp(argv[1],"vm")==0){
            if(argc<3){ fprintf(stderr,"Usage: ys vm <file.y>\n"); return 1; }
            return run_vm(argv[2]);
        }
        if(strcmp(argv[1],"--help")==0||strcmp(argv[1],"-h")==0){
            usage(); return 0;
        }
    }

    /* normal interpret / compile */
    int   do_compile  = 0;
    int   emit_c_only = 0;
    int   backend_c   = 0;
    const char *infile = NULL;
    const char *outfile= NULL;
    Target target = TARGET_LINUX;
#if defined(_WIN32)||defined(_WIN64)
    target=TARGET_WINDOWS;
#elif defined(__APPLE__)
    target=TARGET_MACOS;
#else
    target=TARGET_LINUX;
#endif

    for(int i=1;i<argc;i++){
        if(strcmp(argv[i],"-c")==0||strcmp(argv[i],"--compile")==0){
            do_compile=1;
        } else if(strcmp(argv[i],"--emit-c")==0){
            emit_c_only=1;
        } else if(strcmp(argv[i],"--backend")==0&&i+1<argc){
            i++;
            if(strcmp(argv[i],"c")==0) backend_c=1;
            else if(strcmp(argv[i],"native")==0) backend_c=0;
            else { fprintf(stderr,"ys: unknown backend '%s'\n",argv[i]); return 1; }
        } else if((strcmp(argv[i],"-o")==0||strcmp(argv[i],"--output")==0)&&i+1<argc){
            outfile=argv[++i];
        } else if(strcmp(argv[i],"--target")==0&&i+1<argc){
            i++;
            if(strcmp(argv[i],"linux")==0)        target=TARGET_LINUX;
            else if(strcmp(argv[i],"windows")==0)  target=TARGET_WINDOWS;
            else if(strcmp(argv[i],"macos")==0||strcmp(argv[i],"darwin")==0) target=TARGET_MACOS;
            else if(strcmp(argv[i],"exploidus")==0) target=TARGET_EXPLOIDUS;
            else { fprintf(stderr,"ys: unknown target '%s'\n",argv[i]); return 1; }
        } else if(argv[i][0]!='-'){
            infile=argv[i];
        } else {
            fprintf(stderr,"ys: unknown flag '%s'\n",argv[i]); return 1;
        }
    }

    if(!infile){ usage(); return 1; }

    int n=0; char *src=ys_read_file(infile,&n);
    if(!src){ fprintf(stderr,"ys: cannot open '%s'\n",infile); return 1; }

    char orig_cwd[512] = {0};
#ifndef _WIN32
    if (!getcwd(orig_cwd, sizeof(orig_cwd))) orig_cwd[0] = 0;
#else
    if (!GetCurrentDirectoryA(sizeof(orig_cwd), orig_cwd)) orig_cwd[0] = 0;
#endif

    {   int last_sep=-1;
        for(int di=0;infile[di];di++) if(infile[di]=='/'||infile[di]=='\\') last_sep=di;
        if(last_sep>=0){
            for(int i=0;i<last_sep&&i<510;i++) g_src_dir[i]=infile[i];
            g_src_dir[last_sep]=0;
            if(chdir(g_src_dir)){}
            g_src_dir[0]=0;
            strncpy(g_src_file,infile,511); g_src_file[511]=0;
        }
    }

    Lexer l; lex_init(&l,src,n);
    Node *prog=parse_program(&l);
    if(ys_parse_error_count()>0){
        fprintf(stderr,"%s: %d syntax error(s); not %s\n",infile,ys_parse_error_count(),(do_compile||emit_c_only)?"compiling":"running");
        return 2;
    }

    if(emit_c_only){
        char c_out[512];
        if(!outfile){
            const char *base=infile;
            for(int di=0;infile[di];di++) if(infile[di]=='/'||infile[di]=='\\') base=infile+di+1;
            snprintf(c_out,sizeof(c_out),"%s",base);
            int ol=(int)strlen(c_out);
            if(ol>2&&c_out[ol-2]=='.'&&c_out[ol-1]=='y') c_out[ol-2]=0;
            strcat(c_out,".c");
            outfile=c_out;
        }
        return ys_emit_c(prog,outfile);
    }

    if(do_compile){
        char out_buf[512];
        if(!outfile){
           
            const char *base=infile;
            for(int di=0;infile[di];di++) if(infile[di]=='/'||infile[di]=='\\') base=infile+di+1;
            strncpy(out_buf,base,sizeof(out_buf)-10);
            int ol=(int)strlen(out_buf);
            if(ol>2&&out_buf[ol-2]=='.'&&out_buf[ol-1]=='y') out_buf[ol-2]=0;
            if(target==TARGET_WINDOWS) strcat(out_buf,".exe");
            if(target==TARGET_EXPLOIDUS) strcat(out_buf,".fozu");
            outfile=out_buf;
        }
        if(backend_c){
            char tmp_c[560];
            snprintf(tmp_c,sizeof(tmp_c),"%s.ys_tmp.c",outfile);
            if(ys_emit_c(prog,tmp_c)!=0) return 1;
            char link_flags[512];
            ys_collect_link_flags(prog, link_flags, sizeof(link_flags));
            char cmd[2048];
            const char *cc = getenv("CC");
            if(!cc || !cc[0]) cc = "cc";
            const char *inc1 = orig_cwd[0] ? orig_cwd : ".";
            char bin_dir[512] = ".";
            if (argv[0] && argv[0][0]) {
                snprintf(bin_dir, sizeof(bin_dir), "%s", argv[0]);
                int last_sep = -1;
                for (int bi = 0; bin_dir[bi]; bi++) if (bin_dir[bi] == '/' || bin_dir[bi] == '\\') last_sep = bi;
                if (last_sep >= 0) bin_dir[last_sep] = 0;
                else snprintf(bin_dir, sizeof(bin_dir), ".");
            }
            snprintf(cmd,sizeof(cmd),"%s -std=c11 -O2 -I\"%s/include\" -I\"%s/include\" -I\"%s\" -Iinclude -I. \"%s\" -lm -pthread%s -o \"%s\"",
                     cc, bin_dir, inc1, inc1, tmp_c, link_flags, outfile);
            int crc = system(cmd);
            remove(tmp_c);
            if(crc!=0){
                fprintf(stderr,"ys: C11 backend failed (cc exit %d)\n",crc);
                return 1;
            }
            return 0;
        }
        int rc=ys_compile(prog,target,outfile);
        if(rc!=0) return 1;
    } else {
        Env *env=env_new(NULL);
        eval_program(prog,env);
        return ys_finish(infile);
    }
    return 0;
}

/* The tree-walking interpreter recurses on the C stack (~16 KB per Yolish call), so the
   default 8 MB stack overflowed at ~500 nested calls. Run everything on a 512 MB thread
   stack (reserved lazily by the OS) and enforce YS_MAX_CALL_DEPTH on top of it. */
#ifndef _WIN32
#include <pthread.h>
static int    g_main_argc; static char **g_main_argv; static int g_main_rc;
static void  *ys_main_thread(void *unused){ (void)unused; g_main_rc=ys_real_main(g_main_argc,g_main_argv); return NULL; }
int main(int argc,char **argv){
    pthread_attr_t at; pthread_t th;
    g_main_argc=argc; g_main_argv=argv;
    if(pthread_attr_init(&at)==0 && pthread_attr_setstacksize(&at,(size_t)512<<20)==0
       && pthread_create(&th,&at,ys_main_thread,NULL)==0){
        pthread_join(th,NULL);
        return g_main_rc;
    }
    return ys_real_main(argc,argv);   /* could not get a big stack: run on the normal one */
}
#else
int main(int argc,char **argv){ return ys_real_main(argc,argv); }
#endif
