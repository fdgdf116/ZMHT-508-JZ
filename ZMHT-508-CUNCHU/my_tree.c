#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <fcntl.h>
#include "my_tree.h"
#include "filesystem.h"

#define FILE_PATH_LEN (1024)
// static const unsigned int FILE_PATH_LEN = 1024;

static FILE *tree_fp;
static char file_buff[4096];
static unsigned int bd_size = 4*1024*1024;
static unsigned int bd_offset = 7*4;
#define LB_SWAP_32(DATA) ((((DATA) & 0xff) << 24) | (((DATA) & 0xff00) << 8) | (((DATA) & 0xff0000) >> 8) | (((DATA) >> 24) & 0xff))

static int is_name_too_long(const char *name) {
    return strlen(name) >= 255; // 保留1字节给空字符
}
unsigned long get_file_size(char *file_path){
    unsigned long size = 0;
    struct stat stat_info;

    if(stat(file_path, &stat_info) != 0){
        printf("file not exist\n");
        return -1;
    }

    int fd = open(file_path, O_RDONLY);	
    if (fd < 0) {
        printf("(Error):%s Cannot open file %s\n",__func__,file_path);
        return -1;
    }

    int offset = stat_info.st_size - 12; /* 此偏移存储文件大小 */
    lseek(fd,offset,SEEK_SET);

    int ret = read(fd, &size, 8);
    if (8 != ret ) {
        //printf("Debug read [%s-%d] ret:%d \n", __func__, __LINE__, ret);
        close(fd);
        return -1;
    }

    size = ((unsigned long)LB_SWAP_32((size>>32)&0xFFFFFFFF) << 32) | LB_SWAP_32(size&0xffffffff);

    /* printf("file_path: %s\n", file_path);
    printf("size: 0x%lx\n", size); */

    close(fd);

    return size;
}

static void get_dirent_struct(char path[], int depth)
{
    DIR *p_dir = NULL;
	// char tmp[255];  //路径备份
	/* + */char tmp[FILE_PATH_LEN];  //路径备份
    struct stat stat_info;
    struct dirent *p_dirent = NULL;
    int ret;
    __off_t bd_cnt;
    unsigned long size = 0;

    //打开目录
    p_dir = opendir(path);
    if(p_dir == NULL) {
        printf("opendir error");
        return ;
    }

    while((p_dirent = readdir(p_dir)) != NULL){
		if((strcmp(p_dirent->d_name,"..") == 0) || (strcmp(p_dirent->d_name,".") == 0))
			continue;

        sprintf(tmp,"%s/%s", path, p_dirent->d_name);
        stat(tmp, &stat_info);
        /* + */if (is_name_too_long(p_dirent->d_name)) {
            printf("Warning: Filename too long, may be truncated: %s\n", p_dirent->d_name);
        }

        if(p_dirent->d_type==DT_REG)
        {
            bd_cnt = (stat_info.st_size - bd_offset) / 4;
            struct tm* tmNow = localtime(&stat_info.st_mtim.tv_sec);

            size = get_file_size(tmp);
            /* printf("size: %ld bd_cnt*BD_SIZE: %ld\n", size, bd_cnt*BD_SIZE); */
            /* + */snprintf(file_buff,sizeof(file_buff),"%s|%ld|%04d-%02d-%02d_%02d:%02d:%02d\n", tmp, size, tmNow->tm_year+1900,tmNow->tm_mon+1,tmNow->tm_mday,tmNow->tm_hour+8,tmNow->tm_min,tmNow->tm_sec);
            fputs(file_buff, tree_fp);
            /* + */memset(file_buff,0,sizeof(file_buff));
        } else if(p_dirent->d_type==DT_DIR){
            struct tm* tmNow = localtime(&stat_info.st_mtim.tv_sec);
            /* + */snprintf(file_buff,sizeof(file_buff),"%s|%04d-%02d-%02d_%02d:%02d:%02d\n", tmp, tmNow->tm_year+1900,tmNow->tm_mon+1,tmNow->tm_mday,tmNow->tm_hour+8,tmNow->tm_min,tmNow->tm_sec);
            fputs(file_buff, tree_fp);
            /* + */memset(file_buff,0,sizeof(file_buff));
            get_dirent_struct(tmp, depth+1);
        }
    }

    closedir(p_dir);
    return;
}

static int get_record_id_from_name(const char *name, uint64_t *record_id)
{
    const char *separator = strrchr(name, '_');
    if((separator == NULL) || (record_id == NULL)){
        return 0;
    }

    const char *number = separator + 1;
    if(strlen(number) != 10){
        return 0;
    }
    for(const char *p = number; *p != '\0'; ++p){
        if((*p < '0') || (*p > '9')){
            return 0;
        }
    }

    errno = 0;
    char *end = NULL;
    unsigned long long value = strtoull(number, &end, 10);
    if((errno != 0) || (end == NULL) || (*end != '\0') || (value == 0)){
        return 0;
    }

    *record_id = (uint64_t)value;
    return 1;
}

int compare_desc(const struct dirent **a, const struct dirent **b) {
    uint64_t a_id = 0;
    uint64_t b_id = 0;
    int a_has_id = get_record_id_from_name((*a)->d_name, &a_id);
    int b_has_id = get_record_id_from_name((*b)->d_name, &b_id);

    if(a_has_id && b_has_id){
        if(a_id > b_id){
            return -1;
        }
        if(a_id < b_id){
            return 1;
        }
        return 0;
    }
    if(a_has_id != b_has_id){
        return a_has_id ? -1 : 1;
    }
    return strcmp((*b)->d_name, (*a)->d_name);
}

static void get_dirent_struct_scandir(char path[], int depth)
{
	/* + */char tmp[FILE_PATH_LEN];  //路径备份
    struct stat stat_info;
    struct dirent **p_dirent = NULL;
    int ret;
    __off_t bd_cnt;
    unsigned long size = 0;
    int count = 0;

    //打开目录
    count = scandir(path, &p_dirent, NULL, compare_desc);
    if(count == 0) {
        printf("scandir not scan file ");
        return ;
    }

    for(int i=0; i < count; i++){
		if((strcmp(p_dirent[i]->d_name,"..") == 0) || (strcmp(p_dirent[i]->d_name,".") == 0))
			continue;

        sprintf(tmp,"%s/%s", path, p_dirent[i]->d_name);
        /* + */if (is_name_too_long(p_dirent[i]->d_name)) {
            printf("Warning: Filename too long, may be truncated: %s\n", p_dirent[i]->d_name);
        }
        stat(tmp, &stat_info);

        if(p_dirent[i]->d_type==DT_REG)
        {
            bd_cnt = (stat_info.st_size - bd_offset) / 4;
            struct tm* tmNow = localtime(&stat_info.st_mtim.tv_sec);

            size = get_file_size(tmp);
            /* printf("size: %ld bd_cnt*BD_SIZE: %ld\n", size, bd_cnt*BD_SIZE); */
            /* + */snprintf(file_buff,sizeof(file_buff),"%s|%ld|%04d-%02d-%02d_%02d:%02d:%02d\n", tmp, size, tmNow->tm_year+1900,tmNow->tm_mon+1,tmNow->tm_mday,tmNow->tm_hour+8,tmNow->tm_min,tmNow->tm_sec);
            fputs(file_buff, tree_fp);
            memset(file_buff,0,sizeof(file_buff));
        } else if(p_dirent[i]->d_type==DT_DIR){
            struct tm* tmNow = localtime(&stat_info.st_mtim.tv_sec);
            /* + */snprintf(file_buff,sizeof(file_buff),"%s|%04d-%02d-%02d_%02d:%02d:%02d\n", tmp, tmNow->tm_year+1900,tmNow->tm_mon+1,tmNow->tm_mday,tmNow->tm_hour+8,tmNow->tm_min,tmNow->tm_sec);
            fputs(file_buff, tree_fp);
            memset(file_buff,0,sizeof(file_buff));
            get_dirent_struct_scandir(tmp, depth+1);
        }
        free(p_dirent[i]);
    }
    free(p_dirent);
    return ;
}

int write_dirent_struct_file(char path[],unsigned int BD_COUNT)
{
    int free_size = 0;
    tree_fp = fopen(DIRENT_STRUCT_FILE_PATH, "wb+");
	if (!tree_fp) {
		printf("(Error):%s Cannot open file %s\n",__func__,DIRENT_STRUCT_FILE_PATH);
		return 1;
	}
    free_size = filesystem_get_free_bd_count();
    snprintf(file_buff,sizeof(file_buff),"size:%ld/%ld\n", (BD_COUNT - free_size)*4, BD_COUNT*4);
    fputs(file_buff, tree_fp);
    memset(file_buff,0,sizeof(file_buff));

    snprintf(file_buff,sizeof(file_buff),"%s\n", path);
    fputs(file_buff, tree_fp);
    memset(file_buff,0,sizeof(file_buff));

    get_dirent_struct_scandir(path, 0);
    //get_dirent_struct(path, 0);

    fclose(tree_fp);
    return 0;
}

