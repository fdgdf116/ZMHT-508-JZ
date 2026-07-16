#ifndef _FILESYSTEM_H_
#define _FILESYSTEM_H_

/* #ifdef __cplusplus
extern "C" {
#endif */

#define ZMFS_WRITE_FILE                  (0x0)
#define ZMFS_READ_FILE                   (0x1)

#define ZMFS_BD_MALLOC_ERROR                0xA0000001
#define ZMFS_FILE_NO_EXISTS                 0xA0000002
#define ZMFS_FILE_BD_ERROR                  0xFFFFFFFF

#define BD_COUNT_1T (900*1024)
#define BD_COUNT_2T (1800*1024)
#define BD_COUNT_4T (3500*1024)
#define BD_COUNT_8T (7000*1024)        /* (900*1024) */         /* 1T:900*1024  4T:3600*1024 */
#define BD_SIZE  (4*1024*1024)      /* (1*1024*1024) */

int32_t filesystem_init(unsigned int bd_cnt);
int filesystem_deinit();
int filesystem_open_file(char* name, unsigned char type);
int filesystem_add_bd_map_to_list(unsigned char *bd_map,unsigned int BD_COUNT);
unsigned int filesystem_delete_nvme_dir(char* name,int depth,unsigned char *map);
unsigned int filesystem_delete_nvme_file(char* name);
unsigned int filesystem_sync_file(int fd, unsigned char type);
unsigned int filesystem_nvme_read(int fd);
int filesystem_set_read_offset(int fd, unsigned int start_bd_index);
unsigned int filesystem_nvme_write(int fd, unsigned int bd_num, unsigned int size);
unsigned int filesystem_get_bd_num(int fd);

void save_count_inc();
void* save_free_bd_info();
int start_save_free_bd_info();

unsigned long filesystem_get_file_size(int fd);
unsigned int filesystem_get_file_bd_count(int fd);
unsigned int filesystem_get_free_bd_count();

/* #ifdef __cplusplus
}
#endif */

#endif /* _UTILS_H_ */
