#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>

#include "log.h"
#include "filesystem.h"
#include "my_tree.h"
#include "list.h"
#include "common.h"

#define FILE_NAME_MAX (256)
#define PARAMETER_BYTE (4)
#define MAX_RECURSION_DEPTH (1000)
#define FILE_PATH_LEN (1024)

#define ZMFS_FILE_LINK_OFFST (6 * PARAMETER_BYTE)
#define ZMFS_FILE_STORE_STATE_OFFST (5 * PARAMETER_BYTE)
#define ZMFS_BD_CNT_OFFST (4 * PARAMETER_BYTE)
#define ZMFS_FILE_SIZE_L_OFFST (3 * PARAMETER_BYTE)
#define ZMFS_FILE_SIZE_H_OFFST (2 * PARAMETER_BYTE)
#define ZMFS_FILE_DATA_TAIL_OFFST (1 * PARAMETER_BYTE)

#define NUM_CONVERSION_ARRAY(buf,bd_num) ({ \
	unsigned char *bd_buf = buf;	\
    bd_buf[0] = (bd_num >> 24) & 0xff; \
    bd_buf[1] = (bd_num >> 16) & 0xff; \
    bd_buf[2] = (bd_num >> 8) & 0xff; \
    bd_buf[3] = (bd_num) & 0xff; })

#define ARRAY_CONVERSION_NUM(buf) ({ \
	unsigned char *bd_buf = buf;	            \
    unsigned int val;               \
    val = bd_buf[0] << 24 | bd_buf[1] << 16 | bd_buf[2] << 8 | bd_buf[3]; val;})


struct open_file_info {
    unsigned int head;              /* 打开文件的前四个字节作为头 */
    unsigned char* data;            /* 打开文件读出数据存放的地址？ */
    unsigned int link;
    unsigned int state;
    unsigned int bd_cnt;            /* 文件包含块的个数 */
    unsigned int size_h;
    unsigned int size_l;
    unsigned int tail;
};

struct open_file {
    char name[FILE_NAME_MAX];
    int fd;                         /* 打开的文件的描述符 */
    unsigned char type;
    unsigned int bd_offset;
    unsigned long int size;
    struct open_file_info file_info;
    struct block *save_bd;           /* 文件维护的使用的暂存块指针 */
    struct list_head b_head;        /* 使用到的块，但是没有保存 */
    struct list_head node;          /*  */
};

struct block {
    unsigned int b_num;        /* 块的编号 */
    struct list_head node;
};

struct super_block {
    unsigned int bd_cnt;        /* bd_head链表增加时，bd_cnt++，rw_head链表减少时，bd_cnt-- */
    /* struct list_head rw_head; */   /* 使用的暂存块链表 */ 
    struct list_head bd_head;   /* 空闲的块链表 */
    struct list_head file_head; 
    pthread_mutex_t  bd_mutex_lock;
    pthread_spinlock_t spin_lock;
    pthread_mutex_t  file_mutex_lock;
};

static unsigned int file_head = 0xfa3c55aa;
static unsigned int file_link = 0xffffffff;
static unsigned int file_store = 0xffffaaaa;
static unsigned int file_store_ok = 0xffffbbbb;
static unsigned int file_tail = 0xfa3caa55;
static unsigned int BD_COUNT = 0;
static struct super_block *sb;
unsigned char *buffer_bd = NULL;

static int list_sysfs_enter(struct block *next, struct list_head *head)
{
    if (&next->node == head)
        return 1;
    else
        return 0;
}

static int file_exist(const char *path)
{
    struct stat stat_info;
    return (stat(path, &stat_info)==0);
}


static struct open_file* filesystem_get_list_open_file(int fd)
{
    struct open_file *file = NULL;
    struct list_head *node;

    /* pthread_mutex_lock(&sb->file_mutex_lock); */

    list_for_each(node,&(sb->file_head)){
        file = (struct open_file *)list_entry(node,struct open_file, node);
        if(file->fd != fd)
            continue;
        break;
    }

    /* pthread_mutex_unlock(&sb->file_mutex_lock); */

    return file;
}

int filesystem_add_bd_map_to_list(unsigned char *bd_map,unsigned int bd_count){
    struct block *bd = NULL;
    int ret = 0;
    for(int i = 0 ;i < bd_count ; i++){
        if(bd_map[i] == 1){
            bd = (struct block*)malloc(sizeof(struct block));
            if(bd == NULL) {
                printf("filesystem_delete_nvme_dir: malloc bd size failed\n");
                ret = ZMFS_BD_MALLOC_ERROR;
            }
            memset(bd, 0x0, sizeof(struct block));

            bd->b_num = i;
            list_add_tail(&(bd->node),&(sb->bd_head));
            sb->bd_cnt++;
        }
    }
}

/* name: 路径
   depth: 默认填充0  */
unsigned int filesystem_delete_nvme_dir(char* name,int depth,unsigned char *bd_map){

    DIR *p_dir = NULL;
	char tmp[FILE_PATH_LEN];  //路径备份
    struct dirent *p_dirent = NULL;
    int ret = 0;
    int is_save_file = 0;
    __off_t bd_cnt;
    struct block *bd = NULL;
    struct stat stat_info;

    if (depth > MAX_RECURSION_DEPTH) {
        // fprintf(stderr, "Error: Maximum recursion depth exceeded: %s\n", name);
        printf("(Error):Maximum recursion depth exceeded: %s\n", name);
        return -1;
    }
    //打开目录
    p_dir = opendir(name);
    if(p_dir == NULL) {
        printf("opendir error\n");
        return -1;
    }

    while((p_dirent = readdir(p_dir)) != NULL){
		if((strcmp(p_dirent->d_name,"..") == 0) || (strcmp(p_dirent->d_name,".") == 0))
			continue;

        sprintf(tmp,"%s/%s", name, p_dirent->d_name);
        stat(tmp, &stat_info);
        /* 每个任务下的通道号，即文件 */
        if(p_dirent->d_type==DT_REG)
        {
            int fd = 0;
            unsigned int temp_bd = 0;
            /* 文件 */
            fd = open(tmp, O_RDONLY);
            if (fd < 0) {
                printf("(Error):%s Cannot open file %s\n",__func__,name);
                /* goto error; */
            }
            /* lseek(fd,4,SEEK_SET); */
            read(fd, &temp_bd, 4);
            /* 根据文件头判断是否是存储的文件 */
            is_save_file = ARRAY_CONVERSION_NUM((unsigned char *)&temp_bd) == file_head ? 1 : 0;
            while(is_save_file){
                read(fd, &temp_bd, 4);
                if(temp_bd == 0xFFFFFFFF){
                    printf("read file:%s bd over\n",tmp);
                    break;
                }
                bd_map[ARRAY_CONVERSION_NUM((unsigned char *)&temp_bd)] = 1;

                /* bd = (struct block*)malloc(sizeof(struct block));
                if(bd == NULL) {
                    printf("filesystem_delete_nvme_dir: malloc bd size failed\n");
                    ret = ZMFS_BD_MALLOC_ERROR;
                }
                memset(bd, 0x0, sizeof(struct block));

                bd->b_num = ARRAY_CONVERSION_NUM((unsigned char *)&temp_bd); */
                /* printf("bd->b_num: %d\n",bd->b_num); */
                /* pthread_mutex_lock(&sb->bd_mutex_lock); */
                /* list_add_tail(&(bd->node),&(sb->bd_head));
                sb->bd_cnt++; */
                /* pthread_mutex_unlock(&sb->file_mutex_lock); */
            }
            printf("filesystem_delete_nvme_dir : recovery file: %s\n",tmp);
        } else if(p_dirent->d_type==DT_DIR){
            /* 目录 */
            printf("filesystem_delete_nvme_dir: into sub dir: %s\n",tmp);
            filesystem_delete_nvme_dir(tmp, depth+1, bd_map);
        }
    }
    return 0;
}

unsigned int filesystem_delete_nvme_file(char* name){

    int ret;
    struct block *bd;

    struct stat stat_info;
    stat(name, &stat_info);
    if(stat_info.st_size == 0){
        printf("filesystem_delete_nvme_file: file size is 0\n");
        return -1;
    }
    int fd = 0;
    unsigned int temp_bd = 0;
    /* 文件 */
    fd = open(name, O_RDONLY);
    if (fd < 0) {
        printf("(Error):%s Cannot open file %s\n",__func__,name);
        /* goto error; */
    }
    read(fd, &temp_bd, 4);
    if(ARRAY_CONVERSION_NUM((unsigned char *)&temp_bd) == file_head ? 1 : 0){
        printf("filesystem_delete_nvme_file: file is not save file\n");
        return -1;
    }

    lseek(fd,4,SEEK_SET);
    while(1){
        read(fd, &temp_bd, 4);
        if(temp_bd == 0xFFFFFFFF){
            printf("read file:%s bd over\n",name);
            break;
        }
        bd = (struct block*)malloc(sizeof(struct block));
        if(bd == NULL) {
            printf("filesystem_delete_nvme_file: malloc bd size failed\n");
            ret = ZMFS_BD_MALLOC_ERROR;
        }
        memset(bd, 0x0, sizeof(struct block));

        bd->b_num = ARRAY_CONVERSION_NUM((unsigned char *)&temp_bd);
        /* printf("bd->b_num: %d\n",bd->b_num); */
        /* pthread_mutex_lock(&sb->bd_mutex_lock); */
        list_add_tail(&(bd->node),&(sb->bd_head));
        sb->bd_cnt++;
        /* pthread_mutex_unlock(&sb->file_mutex_lock); */
    }
    printf("filesystem_delete_nvme_file : recovery file: %s\n",name);

    return 0;
}


/* 要先告知打开文件是读还是写，同个文件，读写为单独两个fd 
    type:1读 0写*/
int filesystem_open_file(char* name, unsigned char type)
{
    int ret;
    unsigned int offset;
    struct open_file* file;
    struct stat stat_info;

    if(strlen(name) >= FILE_NAME_MAX) {
        printf("Error: File path too long: %s\n", name);
        return -1;
    }

    file = (struct open_file*)malloc(sizeof(struct open_file));
    if(file == NULL) {
        return -1;
    }

    memset(file, 0x0, sizeof(struct open_file));
    memcpy(file->name, name, strlen(name));


    if(type){
        /* 读 */
        if(stat(name, &stat_info) != 0){
            goto error;
        }

        file->fd = open(name, O_RDONLY);	
        if (file->fd < 0) {
            printf("(Error):%s Cannot open file %s\n",__func__,name);
            goto error;
        }

        file->file_info.data = (unsigned char*)malloc(stat_info.st_size);
        if(file->file_info.data == NULL){
            printf("Debug [%s-%d] \n", __func__, __LINE__);
            goto error;
        }


        ret = read(file->fd, (void *)file->file_info.data,stat_info.st_size);
        if (stat_info.st_size != ret ) {			
			printf("Debug read [%s-%d] ret:%d \n", __func__, __LINE__, ret);
            goto error;
		}

        offset = 0;
        /* 判断头 */
        file->file_info.head = ARRAY_CONVERSION_NUM(file->file_info.data);
        if(file_head != file->file_info.head){
            printf("Debug [%s-%d] val:0x%x \n", __func__, __LINE__, ARRAY_CONVERSION_NUM(file->file_info.data + offset));
            goto error;
        }

        /*获取实际的块个数*/
        offset = stat_info.st_size - ZMFS_BD_CNT_OFFST;
        file->file_info.bd_cnt = ARRAY_CONVERSION_NUM(file->file_info.data + offset);

        /* 判断链接头是不是对的 */
        offset = stat_info.st_size - ZMFS_FILE_LINK_OFFST;
        file->file_info.link = ARRAY_CONVERSION_NUM(file->file_info.data + offset);
        if(file_link != file->file_info.link){
            printf("Debug [%s-%d] val:0x%x \n", __func__, __LINE__, ARRAY_CONVERSION_NUM(file->file_info.data + offset));
            goto error;
        }

        /* 判读文件状态是不是以完成 */
        offset = stat_info.st_size - ZMFS_FILE_STORE_STATE_OFFST;
        file->file_info.state = ARRAY_CONVERSION_NUM(file->file_info.data + offset);
        if(file_store_ok != file->file_info.state){
            printf("Debug [%s-%d] val:0x%x \n", __func__, __LINE__, ARRAY_CONVERSION_NUM(file->file_info.data + offset));
            goto error;
        } 

        /* 获取文件大小 */  /* 这个文件大小是SSD中的文件的大小？ */
        offset = stat_info.st_size - ZMFS_FILE_SIZE_H_OFFST;
        file->file_info.size_h = ARRAY_CONVERSION_NUM(file->file_info.data + offset);

        offset = stat_info.st_size - ZMFS_FILE_SIZE_L_OFFST;
        file->file_info.size_l = ARRAY_CONVERSION_NUM(file->file_info.data + offset);

        file->size = (unsigned long)file->file_info.size_h << 32;
        file->size |= file->file_info.size_l;
        printf("b_cnt:0x%lx size:0x%lx \n",file->file_info.bd_cnt, file->size);
        
        /*判断文件的尾部*/
        offset = stat_info.st_size - ZMFS_FILE_DATA_TAIL_OFFST;
        file->file_info.tail = ARRAY_CONVERSION_NUM(file->file_info.data + offset);
        if(file_tail != file->file_info.tail){
            printf("Debug [%s-%d] val:0x%x \n", __func__, __LINE__, ARRAY_CONVERSION_NUM(file->file_info.data + offset));
            goto error;
        }

    } else {
        /* 写 */
        file->fd = open(name, O_RDWR | O_CREAT, 0666);	
        if (file->fd < 0) {
            printf("(Error):%s Cannot open file %s\n",__func__,name);
            goto error;
        }
        //printf("file->name:%s file->fd:%d\n",file->name,file->fd);

        file->file_info.head = file_head;
        file->file_info.data = NULL;
        file->file_info.bd_cnt = 0;
        file->file_info.link = file_link;
        file->file_info.state = file_store;
        file->file_info.bd_cnt = 0;
        file->file_info.size_h = 0;
        file->file_info.size_l = 0;
        file->file_info.tail = file_tail;
    }

    INIT_LIST_HEAD(&(file->b_head));
    file->save_bd = NULL;
    /* INIT_LIST_HEAD(&(file->rw_head)); */
    file->bd_offset = PARAMETER_BYTE;
    
    list_add_tail(&(file->node),&(sb->file_head));

    return file->fd;
error:
    free(file);
    return -1;
}

unsigned long filesystem_get_file_size(int fd)
{
    int ret = ZMFS_FILE_BD_ERROR;
    struct open_file *file = NULL;
    file = filesystem_get_list_open_file(fd);
    if(file == NULL){
        return 0;
    }
    unsigned long size = ((unsigned long )file->file_info.size_h<<32) | file->file_info.size_l;

    return size;
}

unsigned int filesystem_get_file_bd_count(int fd)
{
    int ret = ZMFS_FILE_BD_ERROR;
    struct open_file *file = NULL;
    file = filesystem_get_list_open_file(fd);
    if(file == NULL){
        return 1;
    }

    return file->file_info.bd_cnt;
}

unsigned int filesystem_get_free_bd_count()
{
    /* int ret = ZMFS_FILE_BD_ERROR;
    struct open_file *file = NULL; */
/*     file = filesystem_get_list_open_file(fd);
    if(file == NULL){
        return 1;
    }
 */
    return sb->bd_cnt;
}

unsigned int filesystem_get_bd_num(int fd)
{
    unsigned int bd_num = ZMFS_FILE_BD_ERROR;
    struct block *bd = NULL;
    struct open_file *file = NULL;
    /* struct list_head *node; */
    struct list_head *pos,*q;

    file = filesystem_get_list_open_file(fd);
    if(file == NULL){
        return bd_num;
    }
    struct timespec start ={0},end ={0};
    clock_gettime(CLOCK_REALTIME,&start);
    /* pthread_mutex_lock(&sb->bd_mutex_lock); */
    pthread_spin_lock(&sb->spin_lock);

    list_for_each_safe(pos, q, &(sb->bd_head)){
        bd = (struct block *)list_entry(pos,struct block, node);
        if(list_empty(&(sb->bd_head))){
            printf("there is no bd");
            break;
        }
        list_del(pos);
        sb->bd_cnt--;
        file->save_bd = bd;
        bd_num = bd->b_num;
        break;
    }
    /* pthread_mutex_unlock(&sb->bd_mutex_lock); */
    pthread_spin_unlock(&sb->spin_lock);
    clock_gettime(CLOCK_REALTIME,&end);
    /* SLOGI("get bd_num:%d used time:%ds%dns\n",bd_num,end.tv_sec-start.tv_sec,end.tv_nsec-start.tv_nsec); */

    return bd_num;
}

unsigned int filesystem_nvme_write(int fd, unsigned int bd_num, unsigned int size)
{
    int ret = ZMFS_FILE_BD_ERROR;
    struct open_file *file = NULL;
    struct block *bd = NULL;
    struct list_head *node;

    file = filesystem_get_list_open_file(fd);
    if(file == NULL){
        return 1;
    }

    /* pthread_mutex_lock(&sb->bd_mutex_lock); */
    /* list_for_each(node,&(file->rw_head)){
        bd = (struct block *)list_entry(node,struct block, node);
        if(bd->b_num != bd_num)
            continue; */       /* 可疑点 */
        //printf("get bd->b_num:%d == bd_num:%d\n",bd->b_num,bd_num);
        /* list_move_tail(&(bd->node),&(file->b_head));
        sb->bd_cnt--;
        file->size += size;
        file->file_info.bd_cnt += 1;
        ret = 0;
        break;
    } */
    if(bd_num == file->save_bd->b_num){
        list_add_tail(&(file->save_bd->node),&(file->b_head));
        /* sb->bd_cnt--; */
        file->size += size;
        file->file_info.bd_cnt += 1;
        ret = 0;
    }else {
        printf("file->save_bd->b_num:%d != bd_num:%d\n",file->save_bd->b_num,bd_num);
    }
    /* printf("file->save_bd->b_num:%d \n",file->save_bd->b_num); */
    /* list_move_tail(&(file->save_bd->node),&(file->b_head)); */

    /* pthread_mutex_unlock(&sb->bd_mutex_lock); */
    /* printf("sb->bd_cnt:%d file->size:%d\n",sb->bd_cnt,file->size); */
    return ret;
}


unsigned int filesystem_nvme_read(int fd)
{
    int num = ZMFS_FILE_BD_ERROR;
    struct open_file *file = NULL;
    unsigned int bd_num_offset_max;
    file = filesystem_get_list_open_file(fd);
    if(file == NULL){
        return 1;
    }

    bd_num_offset_max = (file->file_info.bd_cnt + 1) * PARAMETER_BYTE;
    if(file->bd_offset <= bd_num_offset_max){
        num = ARRAY_CONVERSION_NUM(file->file_info.data + file->bd_offset);
        file->bd_offset += 4;
    }

    return num;
}

int filesystem_set_read_offset(int fd, unsigned int start_bd_index)
{
    struct open_file *file = NULL;
    unsigned int new_bd_offset;
    unsigned int bd_num_offset_max;

    file = filesystem_get_list_open_file(fd);
    if (file == NULL) {
        return -1;
    }

    bd_num_offset_max = (file->file_info.bd_cnt + 1) * PARAMETER_BYTE;
    new_bd_offset = PARAMETER_BYTE + start_bd_index * PARAMETER_BYTE;
    if (new_bd_offset > bd_num_offset_max) {
        return -1;
    }

    file->bd_offset = new_bd_offset;
    return 0;
}

unsigned int filesystem_sync_file(int fd, unsigned char type)
{
    //printf("into filesystem_sync_file\n");
    int ret;
    struct open_file *file = NULL;
    struct list_head * pos = NULL;
    struct list_head * q = NULL;
    struct block *bd = NULL;
    unsigned int offset = 0;
    unsigned int file_size = 0;
    unsigned char *file_data = NULL;
    unsigned int write_size = 0;
    
    if(fd == -1){
        printf("fd is -1\n");
        return -1;
    }
    /* 是否存完成的状态 */
    if(!type){
        file = filesystem_get_list_open_file(fd);
        //printf("file->fd:%d file->name:%s\n",file->fd,file->name);
    } else {
        list_for_each_safe(pos, q, &sb->file_head){
            file = (struct open_file *)list_entry(pos,struct open_file, node);
            if((file->fd != fd)){
                //printf("file->fd:%d != fd:%d file_name:%s\n",file->fd,fd,file->name);
                continue;
            }else{
                //printf("file_name:%s file->fd:%d\n",file->name,file->fd);
                list_del(pos);
                break;
            }
        }
    }

    if(file == NULL){
        printf("file == NULL\n");
        return 1;
    }

    offset = 0;
    if(file->bd_offset != PARAMETER_BYTE){
        /* 读 */
        file_data = file->file_info.data;
        lseek(fd, file->bd_offset, SEEK_SET);

        pthread_mutex_lock(&sb->bd_mutex_lock);
        list_for_each_safe(pos, q, &(file->b_head)){
            bd = list_entry(pos,struct block, node);
            NUM_CONVERSION_ARRAY(file_data, bd->b_num);
            ret = write(fd, file_data, PARAMETER_BYTE);
            if(ret == PARAMETER_BYTE) {
                ret = 0;
                file->bd_offset += PARAMETER_BYTE;
                list_del(pos);
                free(bd);
            }
	    }
        pthread_mutex_unlock(&sb->bd_mutex_lock);

        file_size = ZMFS_FILE_LINK_OFFST;

    } else {
        /* 写 */
        file_size = (file->file_info.bd_cnt * PARAMETER_BYTE) + ZMFS_FILE_LINK_OFFST + PARAMETER_BYTE;
        file->file_info.data = (char*)malloc(file_size);
        if(file->file_info.data == NULL){
            ret = 5;
            printf("malloc error \n");
        }

        file_data = file->file_info.data;
        NUM_CONVERSION_ARRAY(file_data + offset, file->file_info.head);
        offset += PARAMETER_BYTE;

        pthread_mutex_lock(&sb->bd_mutex_lock);
        list_for_each_safe(pos, q, &file->b_head){
            bd = (struct block *)list_entry(pos,struct block,node);
            NUM_CONVERSION_ARRAY(file_data + offset, bd->b_num);
            offset += PARAMETER_BYTE;

            file->bd_offset += PARAMETER_BYTE;
            list_del(pos);
            free(bd);
        }
        pthread_mutex_unlock(&sb->bd_mutex_lock);
    }


    NUM_CONVERSION_ARRAY(file_data + offset, file->file_info.link);
    offset += PARAMETER_BYTE;

    if(type){
        file->file_info.state = file_store_ok;
    }
    NUM_CONVERSION_ARRAY(file_data + offset, file->file_info.state);
    offset += PARAMETER_BYTE;

    NUM_CONVERSION_ARRAY(file_data + offset, file->file_info.bd_cnt);
    offset += PARAMETER_BYTE;

    write_size = file->size & 0xffffffff;
    NUM_CONVERSION_ARRAY(file_data + offset, write_size);
    offset += PARAMETER_BYTE;

    write_size = (file->size >> 32) & 0xffffffff;
    NUM_CONVERSION_ARRAY(file_data + offset, write_size);
    offset += PARAMETER_BYTE;

    NUM_CONVERSION_ARRAY(file_data + offset, file->file_info.tail);
    offset += PARAMETER_BYTE;

    ret = write(fd, file_data, file_size);
    if(ret == file_size) {
        ret = 0;
        printf("sync file:%s ok \n",file->name );
    }

    if(type){
        free(file->file_info.data);
        close(file->fd);
        free(file);
    }
    return ret;
}

static unsigned char* zmfs_bd_save = "/run/media/mmcblk0p4/bd_save.raw";
static unsigned char* zmfs_bd_save_back = "/run/media/mmcblk0p4/bd_save_back.raw";
volatile unsigned int save_count_ = 0;

void save_count_inc(){
    save_count_++;
    printf("set save_count_ :%d\n",save_count_);
}

char thread_interrupt;
pthread_t save_tid;

/* 每一秒循环，将sb->bd_head空闲块保存到bd_save.raw */
void* bd_save_pthread(void* arg)
{
    int fd, ret;
    struct block *bd = NULL;
    struct list_head *node;
    thread_interrupt = 0;
    unsigned int count = 0;
    

    unsigned char bd_num_buf[PARAMETER_BYTE + 1];

    clock_t start =0, end = 0;
    fd = open(zmfs_bd_save, O_RDWR | O_CREAT, 0666);
    ftruncate(fd,0);
    lseek(fd,0,SEEK_SET);
    if (fd < 0) {
        printf("(Error):%s Cannot open file\n",__func__);
    }

    NUM_CONVERSION_ARRAY(bd_num_buf, file_head);
    ret = write(fd, bd_num_buf, PARAMETER_BYTE);
    if(ret != PARAMETER_BYTE) {
        printf("----a-------\n");
    } 
    start = clock();
    pthread_mutex_lock(&sb->bd_mutex_lock);
    /* 只维护空闲块，所以保存时需要将暂存块作为空闲块保存，由于取块时是从空闲链表头取，所以在空闲块保存前保存暂存块 */
    /* 此操作之影响下次启动时读取块的顺序，对当前运行没有影响 */
    /* list_for_each(node,&(sb->rw_head)){
        bd = (struct block *)list_entry(node,struct block, node);
        NUM_CONVERSION_ARRAY(bd_num_buf, bd->b_num);
        ret = write(fd, bd_num_buf, PARAMETER_BYTE);
        if(ret != PARAMETER_BYTE) {
            printf("----a-------\n");
        } 
    } */
    list_for_each(node,&(sb->bd_head)){
        bd = (struct block *)list_entry(node,struct block, node);
        NUM_CONVERSION_ARRAY(bd_num_buf, bd->b_num);
        /* ret = write(fd, bd_num_buf, PARAMETER_BYTE);
        if(ret != PARAMETER_BYTE) {
            printf("----a-------\n");
        }  */
        memcpy(buffer_bd+(count*PARAMETER_BYTE), bd_num_buf, PARAMETER_BYTE);
        count++;
        if(thread_interrupt)
            break;
    }
    for(int i = 0;i<count*PARAMETER_BYTE;){
        ret = write(fd, buffer_bd+i, count*PARAMETER_BYTE);
        i = i+ret;
        /* if(ret != count*PARAMETER_BYTE) {
            printf("----a------- ret:%d\n",ret);
        } */
    }
    
    pthread_mutex_unlock(&sb->bd_mutex_lock);
    end = clock();
    printf("----------used time %dms------------",end-start);
    NUM_CONVERSION_ARRAY(bd_num_buf, file_tail);
    ret = write(fd, bd_num_buf, PARAMETER_BYTE);
    printf("save_free_bd_info: save bd_save.raw\n");
    if(ret != PARAMETER_BYTE) {
        printf("----a-------\n");
    }
    close(fd);
    /* 备份操作 */
    char cmd[FILE_PATH_LEN] = {0};
    sprintf(cmd,"cp %s %s",zmfs_bd_save,zmfs_bd_save_back);
    system(cmd);
    sync();

    thread_interrupt = 1;
    return NULL;
}

int start_save_free_bd_info(){
    if(!thread_interrupt){
        printf("thread is alive\n");
        thread_interrupt = 1;
        pthread_join(save_tid,NULL);
        pthread_detach(save_tid);

        pthread_create(&save_tid, NULL, bd_save_pthread, NULL);
    }else if(thread_interrupt){
        printf("thread start\n");

        /* pthread_join(save_tid,NULL); */
        pthread_create(&save_tid, NULL, bd_save_pthread, NULL);
    }

    return 0;
}

void* save_free_bd_info()
{
    int fd, ret;
    struct block *bd = NULL;
    struct list_head *node;
    unsigned char bd_num_buf[PARAMETER_BYTE + 1];

    clock_t start =0, end = 0;
    fd = open(zmfs_bd_save, O_RDWR | O_CREAT, 0666);
    ftruncate(fd,0);
    lseek(fd,0,SEEK_SET);
    if (fd < 0) {
        printf("(Error):%s Cannot open file\n",__func__);
    }

    NUM_CONVERSION_ARRAY(bd_num_buf, file_head);
    ret = write(fd, bd_num_buf, PARAMETER_BYTE);
    if(ret != PARAMETER_BYTE) {
        printf("----a-------\n");
    } 
    start = clock();
    pthread_mutex_lock(&sb->bd_mutex_lock);
    /* 只维护空闲块，所以保存时需要将暂存块作为空闲块保存，由于取块时是从空闲链表头取，所以在空闲块保存前保存暂存块 */
    /* 此操作之影响下次启动时读取块的顺序，对当前运行没有影响 */
    /* list_for_each(node,&(sb->rw_head)){
        bd = (struct block *)list_entry(node,struct block, node);
        NUM_CONVERSION_ARRAY(bd_num_buf, bd->b_num);
        ret = write(fd, bd_num_buf, PARAMETER_BYTE);
        if(ret != PARAMETER_BYTE) {
            printf("----a-------\n");
        } 
    } */
    list_for_each(node,&(sb->bd_head)){
        bd = (struct block *)list_entry(node,struct block, node);
        NUM_CONVERSION_ARRAY(bd_num_buf, bd->b_num);
        ret = write(fd, bd_num_buf, PARAMETER_BYTE);
        if(ret != PARAMETER_BYTE) {
            printf("----a-------\n");
        } 
    }
    pthread_mutex_unlock(&sb->bd_mutex_lock);
    end = clock();
    printf("----------used time %dms------------",end-start);
    NUM_CONVERSION_ARRAY(bd_num_buf, file_tail);
    ret = write(fd, bd_num_buf, PARAMETER_BYTE);
    printf("save_free_bd_info: save bd_save.raw\n");
    if(ret != PARAMETER_BYTE) {
        printf("----a-------\n");
    }
    close(fd);
    /* 备份操作 */
    char cmd[FILE_PATH_LEN] = {0};
    sprintf(cmd,"cp %s %s",zmfs_bd_save,zmfs_bd_save_back);
    system(cmd);
    sync();

    return NULL;
}


int32_t filesystem_init(unsigned int bd_cnt)
{
    int ret = 0;
    struct block *bd;
    struct list_head *pos,*n;
    /* pthread_t save_tid; */
    struct stat stat_info;
    int bd_num;
    unsigned char* file_buf;
    int fd = -1;
    unsigned int bd_offset;
    thread_interrupt = 1;
    BD_COUNT = bd_cnt;

    sb = (struct super_block*)malloc(sizeof(struct super_block));
    if(sb == NULL)
        return 1;
    
    memset(sb, 0, sizeof(struct super_block));

    buffer_bd = (unsigned char *)malloc(BD_COUNT*PARAMETER_BYTE);
    if(buffer_bd == NULL){
        printf("malloc error \n");
        return -1;
    }
    memset(buffer_bd, 0 ,BD_COUNT*PARAMETER_BYTE);

    INIT_LIST_HEAD(&(sb->bd_head));
    /* INIT_LIST_HEAD(&(sb->rw_head)); */
    INIT_LIST_HEAD(&(sb->file_head));
    sb->bd_cnt = 0;

    if (pthread_mutex_init(&sb->bd_mutex_lock, NULL) != 0) {
        printf("read mutex init failed\n");
        ret = 1;
        goto error_1;
    }

    if (pthread_mutex_init(&sb->file_mutex_lock, NULL) != 0) {
        printf("read mutex init failed\n");
        ret = 1;
        goto error_1;
    }
    
    if(pthread_spin_init(&sb->spin_lock,PTHREAD_PROCESS_PRIVATE) != 0){
        printf("spin lock init failed\n");
        ret = 1;
        goto error_1;
    }

    if(stat(zmfs_bd_save, &stat_info) == 0){
        fd = open(zmfs_bd_save, O_RDONLY);	
        if (fd < 0) {
            printf("(Error):%s Cannot open file %s\n",__func__,zmfs_bd_save);
            goto error_1;
        }

        file_buf = (unsigned char*)malloc(stat_info.st_size);
        if(file_buf == NULL) {
            printf("malloc bd buff error \n");
            goto error_1;
        }

        ret = read(fd, file_buf, stat_info.st_size);
        if(ret != stat_info.st_size){
            printf("read bd data error \n");
            goto error_1;
        }
        

        for(bd_num = 1; bd_num < ((stat_info.st_size / 4) - 1);bd_num++){
            bd = (struct block*)malloc(sizeof(struct block));
            if(bd == NULL) {
                ret = ZMFS_BD_MALLOC_ERROR;
                goto error_2;
            }

            memset(bd, 0x0, sizeof(struct block));
            bd_offset = bd_num*4;
            bd->b_num = ARRAY_CONVERSION_NUM(file_buf + bd_offset);
            list_add_tail(&(bd->node),&(sb->bd_head));
            sb->bd_cnt++;
        }

    } else {
        printf("Debug [%s-%d] \n", __func__, __LINE__);
        /* 没有相关的配置文件则进行分配 */
        for(bd_num = 0; bd_num < bd_cnt;bd_num++){
            bd = (struct block*)malloc(sizeof(struct block));
            if(bd == NULL) {
                ret = ZMFS_BD_MALLOC_ERROR;
                goto error_2;
            }

            memset(bd, 0x0, sizeof(struct block));
            bd->b_num = bd_num;
            list_add_tail(&(bd->node),&(sb->bd_head));
            sb->bd_cnt++;
        }
        /* save_free_bd_info(); */
    }

    /* pthread_create(&save_tid, NULL, bd_save_pthread, NULL); */

    return 0;

error_2:
    list_for_each_safe(pos, n, &sb->bd_head){
		bd = (struct block *)list_entry(pos,struct block,node);
		list_del(pos);
        sb->bd_cnt--;
		free(bd);
	}
error_1:
    if(fd > 0){
        free(file_buf);
        close(fd);
    }
    free(sb);
    return ret;
}

int filesystem_deinit(){
    struct block *bd;
    struct list_head *pos,*n;
    list_for_each_safe(pos, n, &sb->bd_head){
		bd = (struct block *)list_entry(pos,struct block,node);
		list_del(pos);
        sb->bd_cnt--;
		free(bd);
	}
    free(sb);
    free(buffer_bd);
    sb = NULL;
    return 0;
}
