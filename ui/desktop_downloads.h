/* SPDX-License-Identifier: MIT */
/* XDG Downloads inside the shared browser and Files screens. */
#include <glib.h>

static char *desktop_download_path(void){
    const char *path=g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    return path&&g_path_is_absolute(path)?g_strdup(path):g_build_filename(g_get_home_dir(),"Downloads",NULL);
}

static bool desktop_download_scan(App *a){
    static struct stat previous;
    char *path=desktop_download_path();
    DIR *dir=opendir(path);g_free(path);
    if(!dir){
        bool changed=a->web_file_count!=0;
        a->web_file_count=0;memset(&previous,0,sizeof(previous));return changed;
    }
    int fd=dirfd(dir);struct stat folder;
    if(fstat(fd,&folder)<0){closedir(dir);return false;}
    if(previous.st_dev==folder.st_dev&&previous.st_ino==folder.st_ino&&
       previous.st_mtim.tv_sec==folder.st_mtim.tv_sec&&previous.st_mtim.tv_nsec==folder.st_mtim.tv_nsec){
        closedir(dir);return false;
    }
    previous=folder;a->web_file_count=0;
    struct dirent *entry;
    while((entry=readdir(dir))){
        if(entry->d_name[0]=='.'||!g_utf8_validate(entry->d_name,-1,NULL))continue;
        struct stat st;
        if(fstatat(fd,entry->d_name,&st,AT_SYMLINK_NOFOLLOW)||!S_ISREG(st.st_mode))continue;
        int n=a->web_file_count;
        while(n>0){
            struct WebFile *older=&a->web_files[n-1];
            if(older->mtime>st.st_mtime||(older->mtime==st.st_mtime&&strcmp(older->name,entry->d_name)<=0))break;
            n--;
        }
        if(n>=64)continue;
        if(a->web_file_count<64)a->web_file_count++;
        memmove(&a->web_files[n+1],&a->web_files[n],(size_t)(a->web_file_count-n-1)*sizeof(a->web_files[0]));
        struct WebFile *file=&a->web_files[n];
        copy(file->name,sizeof(file->name),entry->d_name);
        copy(file->where,sizeof(file->where),"Downloads");
        file->size=(uint64_t)st.st_size;file->mtime=st.st_mtime;
    }
    closedir(dir);return true;
}

static bool desktop_download_open(App *a,const char *name){
    if(a->job.pid){toast(a,"Wait for the current Files operation");return true;}
    char *path=desktop_download_path();
    bool ready=g_mkdir_with_parents(path,0700)==0;g_free(path);
    if(!ready){toast(a,"Could not open the Downloads folder");return true;}
    copy(a->web_show_where,sizeof(a->web_show_where),"xdg-download");
    copy(a->web_show_file,sizeof(a->web_show_file),name?name:"");
    a->web_file_sheet=-1;a->web_page=0;
    screen(a,FILE_VOLUMES);
    if(!start_files_job(a,J_FS_INVENTORY)){
        a->web_show_where[0]=a->web_show_file[0]=0;
        screen(a,WEB_BROWSER);a->web_page=1;toast(a,"Could not refresh Files");
    }
    return true;
}

/* The destination can be localized, on a removable device, or outside Home.
   Select the longest mounted directory prefix from the fresh Files inventory. */
static int desktop_download_inventory(App *a){
    a->web_show_where[0]=0;
    char *path=desktop_download_path(),*resolved=realpath(path,NULL);g_free(path);
    int choice=-1;size_t longest=0;
    for(int n=0;resolved&&n<a->volume_count;n++){
        const FileVolume *volume=&a->volumes[n];const char *base=volume->mountpoint;
        size_t length=strlen(base);
        if(!volume->mounted||length<=longest||strncmp(resolved,base,length))continue;
        if(length==1||!resolved[length]||resolved[length]=='/'){choice=n;longest=length;}
    }
    bool ok=false,select_file=a->web_show_file[0]!=0;
    if(choice>=0){
        const char *relative=longest==1?resolved:resolved+longest;
        if(!*relative)relative="/";
        if(strlen(relative)+strlen(a->web_show_file)+2<sizeof(a->fs_selected.path)&&strlen(relative)<sizeof(a->fs_path)){
            a->volume_index=choice;copy(a->volume_id,sizeof(a->volume_id),a->volumes[choice].id);
            copy(a->fs_path,sizeof(a->fs_path),relative);copy(a->fs_open_root,sizeof(a->fs_open_root),relative);
            a->fs_back_to_web=true;reset_browser(a);memset(&a->fs_selected,0,sizeof(a->fs_selected));ok=true;
            if(select_file){
                char *file=g_build_filename(relative,a->web_show_file,NULL);
                copy(a->fs_selected.path,sizeof(a->fs_selected.path),file);g_free(file);
                copy(a->fs_selected.name,sizeof(a->fs_selected.name),a->web_show_file);
                copy(a->fs_selected.type,sizeof(a->fs_selected.type),"file");a->fs_link_resolved=false;
            }
        }
    }
    free(resolved);a->web_show_file[0]=0;
    if(!ok){a->web_page=1;screen(a,WEB_BROWSER);toast(a,"The Downloads folder is unavailable");return J_NONE;}
    screen(a,select_file?FILE_INFO:FILE_BROWSER);
    return select_file?J_FS_STAT:J_FS_LIST;
}
