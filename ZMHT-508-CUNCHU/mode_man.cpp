#include "mode_man.h"
#include "h_fpga.h"
#include "x_hardware.h"
#include "x_info.h"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#define DATA_PORT 9010
namespace mode {
using namespace hardware;

namespace {

const uint64_t kMaxRecordId = 9999999999ULL;
const uint64_t kMaxNextRecordId = kMaxRecordId + 1;
const char kRecordSequenceFile[] = APP_CONFIG_DIR "record_sequence.dat";
const char kRecordSequenceBackup[] = APP_CONFIG_DIR "record_sequence_back.dat";

bool IsDecimalString(const char *text)
{
    if((text == NULL) || (*text == '\0')){
        return false;
    }

    for(const char *p = text; *p != '\0'; ++p){
        if((*p < '0') || (*p > '9')){
            return false;
        }
    }
    return true;
}

bool ParseRecordIdFromName(const char *name, uint64_t *record_id)
{
    const char *separator = strrchr(name, '_');
    if((separator == NULL) || (record_id == NULL)){
        return false;
    }

    const char *number = separator + 1;
    if((strlen(number) != 10) || !IsDecimalString(number)){
        return false;
    }

    errno = 0;
    char *end = NULL;
    unsigned long long value = strtoull(number, &end, 10);
    if((errno != 0) || (end == NULL) || (*end != '\0') || (value == 0) || (value > kMaxRecordId)){
        return false;
    }

    *record_id = static_cast<uint64_t>(value);
    return true;
}

bool ReadRecordSequenceFile(const char *path, uint64_t *next_id)
{
    FILE *fp = fopen(path, "r");
    if(fp == NULL){
        return false;
    }

    char magic[32] = {0};
    unsigned long long value = 0;
    int fields = fscanf(fp, "%31s %llu", magic, &value);
    fclose(fp);
    if((fields != 2) || (strcmp(magic, "RSEQ1") != 0) ||
       (value == 0) || (value > kMaxNextRecordId)){
        return false;
    }

    *next_id = static_cast<uint64_t>(value);
    return true;
}

int ScanMaxRecordId(const char *path, uint64_t *max_record_id)
{
    DIR *dir = opendir(path);
    if(dir == NULL){
        return -1;
    }

    uint64_t max_id = 0;
    struct dirent *entry = NULL;
    while((entry = readdir(dir)) != NULL){
        if((strcmp(entry->d_name, ".") == 0) || (strcmp(entry->d_name, "..") == 0)){
            continue;
        }

        char full_path[PATH_MAX] = {0};
        int len = snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);
        if((len < 0) || ((size_t)len >= sizeof(full_path))){
            continue;
        }

        struct stat info;
        if((lstat(full_path, &info) != 0) || !S_ISDIR(info.st_mode)){
            continue;
        }

        uint64_t id = 0;
        if(ParseRecordIdFromName(entry->d_name, &id) && (id > max_id)){
            max_id = id;
        }
    }
    closedir(dir);

    *max_record_id = max_id;
    return 0;
}

int WriteAll(int fd, const char *buffer, size_t size)
{
    size_t written = 0;
    while(written < size){
        ssize_t ret = write(fd, buffer + written, size - written);
        if(ret < 0){
            if(errno == EINTR){
                continue;
            }
            return -1;
        }
        if(ret == 0){
            return -1;
        }
        written += static_cast<size_t>(ret);
    }
    return 0;
}

int WriteRecordSequenceFile(const char *path, uint64_t next_id)
{
    char temp_path[PATH_MAX] = {0};
    int path_len = snprintf(temp_path, sizeof(temp_path), "%s.tmp", path);
    if((path_len < 0) || ((size_t)path_len >= sizeof(temp_path))){
        return -1;
    }

    int fd = open(temp_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if(fd < 0){
        log("open record sequence temp file failed: %s errno:%d", temp_path, errno);
        return -1;
    }

    char buffer[64] = {0};
    int length = snprintf(buffer, sizeof(buffer), "RSEQ1 %llu\n",
                          static_cast<unsigned long long>(next_id));
    int ret = 0;
    if((length < 0) || ((size_t)length >= sizeof(buffer))){
        ret = -1;
    }else if(WriteAll(fd, buffer, static_cast<size_t>(length)) != 0){
        ret = -1;
    }else if(fsync(fd) != 0){
        ret = -1;
    }

    if(close(fd) != 0){
        ret = -1;
    }
    if((ret == 0) && (rename(temp_path, path) != 0)){
        log("rename record sequence file failed: %s -> %s errno:%d",
            temp_path, path, errno);
        ret = -1;
    }
    if(ret != 0){
        unlink(temp_path);
    }
    return ret;
}

int RemoveTree(const char *path)
{
    struct stat info;
    if(lstat(path, &info) != 0){
        return (errno == ENOENT) ? 0 : -1;
    }

    if(!S_ISDIR(info.st_mode)){
        return unlink(path);
    }

    DIR *dir = opendir(path);
    if(dir == NULL){
        return -1;
    }

    int ret = 0;
    struct dirent *entry = NULL;
    while((entry = readdir(dir)) != NULL){
        if((strcmp(entry->d_name, ".") == 0) || (strcmp(entry->d_name, "..") == 0)){
            continue;
        }

        char child[PATH_MAX] = {0};
        int len = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if((len < 0) || ((size_t)len >= sizeof(child)) || (RemoveTree(child) != 0)){
            ret = -1;
            break;
        }
    }
    closedir(dir);

    if((ret == 0) && (rmdir(path) != 0)){
        ret = -1;
    }
    return ret;
}

int ClearDirectoryContents(const char *path)
{
    DIR *dir = opendir(path);
    if(dir == NULL){
        return -1;
    }

    int ret = 0;
    struct dirent *entry = NULL;
    while((entry = readdir(dir)) != NULL){
        if((strcmp(entry->d_name, ".") == 0) || (strcmp(entry->d_name, "..") == 0)){
            continue;
        }

        char child[PATH_MAX] = {0};
        int len = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if((len < 0) || ((size_t)len >= sizeof(child)) || (RemoveTree(child) != 0)){
            log("remove record path failed: %s errno:%d", child, errno);
            ret = -1;
            break;
        }
    }
    closedir(dir);
    return ret;
}

int DirectoryIsEmpty(const char *path, bool *is_empty)
{
    DIR *dir = opendir(path);
    if(dir == NULL){
        return -1;
    }

    *is_empty = true;
    struct dirent *entry = NULL;
    while((entry = readdir(dir)) != NULL){
        if((strcmp(entry->d_name, ".") != 0) && (strcmp(entry->d_name, "..") != 0)){
            *is_empty = false;
            break;
        }
    }
    closedir(dir);
    return 0;
}

int RemoveBdStateFiles()
{
    const char *files[] = {
        APP_CONFIG_DIR "bd_save.raw",
        APP_CONFIG_DIR "bd_save_back.raw",
    };
    int ret = 0;
    for(size_t i = 0; i < (sizeof(files) / sizeof(files[0])); ++i){
        if((unlink(files[i]) != 0) && (errno != ENOENT)){
            log("remove bd state file failed: %s errno:%d", files[i], errno);
            ret = -1;
        }
    }
    return ret;
}

} // namespace

IMPLEMENT_SINGLETON(ModeManager)

ModeManager::ModeManager(){
    init_done_=false;
    send_socket_ = nullptr;preview_socket_ = nullptr;
    storage_operation_mutex_.Init();
}
ModeManager::~ModeManager(){
    /* no */
}

int ModeManager::LoadRecordSequence()
{
    uint64_t persisted_next = 0;
    bool has_persisted = ReadRecordSequenceFile(kRecordSequenceFile, &persisted_next);
    if(!has_persisted){
        has_persisted = ReadRecordSequenceFile(kRecordSequenceBackup, &persisted_next);
        if(has_persisted){
            log("record sequence primary file invalid, use backup");
        }
    }

    uint64_t max_record_id = 0;
    int scan_ret = ScanMaxRecordId(FILESYSTEM_ROOT, &max_record_id);
    if(scan_ret != 0){
        log("scan record directories failed: %s errno:%d", FILESYSTEM_ROOT, errno);
    }

    uint64_t next_id = 1;
    if(max_record_id >= kMaxRecordId){
        next_id = kMaxNextRecordId;
    }else if(max_record_id > 0){
        next_id = max_record_id + 1;
    }

    if(has_persisted && (persisted_next > next_id)){
        next_id = persisted_next;
    }

    next_record_id_ = next_id;
    log("record sequence loaded: next_record_id:%llu max_record_id:%llu persisted:%d",
        static_cast<unsigned long long>(next_record_id_),
        static_cast<unsigned long long>(max_record_id),
        has_persisted ? 1 : 0);
    return OK;
}

int ModeManager::SaveRecordSequence(uint64_t next_id)
{
    if((next_id == 0) || (next_id > kMaxNextRecordId)){
        log("invalid next record id: %llu", static_cast<unsigned long long>(next_id));
        return -1;
    }

    if(WriteRecordSequenceFile(kRecordSequenceFile, next_id) != 0){
        return -1;
    }
    if(WriteRecordSequenceFile(kRecordSequenceBackup, next_id) != 0){
        log("write record sequence backup failed, primary is valid");
    }
    sync();
    return 0;
}

int ModeManager::ReserveNextRecordId(uint64_t *record_id)
{
    if((record_id == NULL) || (next_record_id_ > kMaxRecordId)){
        log("record sequence exhausted: next_record_id:%llu",
            static_cast<unsigned long long>(next_record_id_));
        return -1;
    }

    uint64_t reserved_id = next_record_id_;
    uint64_t following_id = reserved_id + 1;
    if(SaveRecordSequence(following_id) != 0){
        log("reserve record id failed: %llu",
            static_cast<unsigned long long>(reserved_id));
        return -1;
    }

    next_record_id_ = following_id;
    *record_id = reserved_id;
    return 0;
}

int ModeManager::ResetRecordSequence()
{
    if(SaveRecordSequence(1) != 0){
        log("reset record sequence failed");
        return -1;
    }

    next_record_id_ = 1;
    log("record sequence reset: next_record_id:1");
    return 0;
}

int ModeManager::Init(){
    if(init_done_)return 0;
    int ret = 0;
    send_socket_ = new Relink(9010,nullptr);
    send_socket_->Init();
#if 1
    preview_socket_ = new Relink(9012,nullptr);
    preview_socket_->Init();
#endif
/* 1.Init Nvme */
    int set_mps = 0;
    ret = HardwareXml::GetInstance()->GetAttributeByInt("/system/hardware/nvme_prp_size", "prp_size", &prp_size_);
    if(prp_size_ == 0x10000){
        set_mps = 6;
    }else if(prp_size_ == 0x20000){
        set_mps = 7;
    }else if(prp_size_ == 0x200000){
        set_mps = 15;
    }else if(prp_size_ == 0x100000){
        set_mps = 15;
    }else {
        prp_size_ = 0x200000;
        set_mps = 15;
    }
    log("prp_size_:%d set_mps:%d",prp_size_,set_mps);
    for(int i=0;i<NCQ_NUM;i++){
        unsigned long nvme_addr, xdma_ctrl_addr;int nvme_size, xdma_size;ret=0;
        std::string tmp = "/system/hardware/nvme_controler/index_" + std::to_string(i);
        ret |= HardwareXml::GetInstance()->GetAttributeByInt64(tmp.data(), "nvme_addr", &nvme_addr);
		ret |= HardwareXml::GetInstance()->GetAttributeByInt(tmp.data(), "nvme_size", &nvme_size);
		ret |= HardwareXml::GetInstance()->GetAttributeByInt64(tmp.data(), "xdma_ctrl_addr", &xdma_ctrl_addr);
		ret |= HardwareXml::GetInstance()->GetAttributeByInt(tmp.data(), "xdma_size", &xdma_size);
		if(ret) {
            SendEvent(event::EVENT_ERROR,event::XML_NO_FOUND,"get xml info error.!!!!!!");
            log("get nvme_addr and xdma_addr error.!!!!!!");
			return -1;
        }
        /* nvme_addr:0xb0000000,0xb0010000,0xb0020000,0xb0030000     size:0x10000 */
        /* xdma_addr:0x500000000,0x520000000,0x540000000,0x560000000 size:0x20000000=512MB */
        int * nvme_vir = MapAddrPhy2Vir(nvme_addr, nvme_size);
        int * xdma_ctrl_vir = MapAddrPhy2Vir(xdma_ctrl_addr, xdma_size);
        ncq_[i] = new NvmeCmdQueue(i,xdma_ctrl_vir,nvme_vir);
        ncq_[i]->Init(set_mps);
    }

/* 3.record replay DDR */
    int  ssd_size = 0;
    ret = HardwareXml::GetInstance()->GetAttributeByInt("/system/hardware/sig_ssd_size_TB", "ssd_size", &ssd_size);
    ssd_size = ncq_[0]->Get_SSD_size_T();
    if(ssd_size == 1){BD_COUNT = BD_COUNT_1T;}
    else if(ssd_size == 2){BD_COUNT = BD_COUNT_2T;}
    else if(ssd_size == 4){BD_COUNT = BD_COUNT_4T;}
    else if(ssd_size == 8){BD_COUNT = BD_COUNT_8T;}
    log("ssd_size: %d BD_COUNT:0x%x", ssd_size , BD_COUNT);

    ssd_size_ = ssd_size;
    network::Exception::GetInstance()->SetSSD_Msg(ssd_size, ncq_[0]->Get_SSD_vid());
	ret = HardwareXml::GetInstance()->GetAttributeByInt("/system/hardware/channel", "num", &record_num);
    for(int i=0;i<record_num;i++){
        record_[i] = new RecordChannel(i,0,ncq_,BD_COUNT);
        record_[i]->Init();
    }
    replay_ = new ReplayChannel(0,0,ncq_,send_socket_,preview_socket_);
    replay_->Init();

/* 4.preview init */
    preview_ = new PreviewChannel();
    preview_->Init(preview_socket_,record_);

/* 5.filesystem Init */
    ret = filesystem_init(BD_COUNT);
    if(ret != 0){
        log("init filesystem error \n");
    }
    LoadRecordSequence();
    bd_map = (unsigned char *)malloc(BD_COUNT);
    sleep(2);
/* 6.name ruler init */
    string prefix = "Chn_" ,suffix = ".dat";
    ret = HardwareXml::GetInstance()->GetAttributeByString("/system/hardware/name_ruler_config", "prefix", &prefix);
    ret |= HardwareXml::GetInstance()->GetAttributeByString("/system/hardware/name_ruler_config", "suffix", &suffix);
    if(ret != 0){
        log("get channel num error \n");
    }
    log("name ruler read prefix:%s suffix:%s\n",prefix.data(),suffix.data());

    prefix_ = (char *)malloc(64);
    suffix_ = (char *)malloc(16);
    memset(prefix_,0,64);
    memset(suffix_,0,16);
    memcpy(prefix_, prefix.data(), strlen(prefix.data()));
    memcpy(suffix_, suffix.data(), strlen(suffix.data()));

    port_state_ = NO_WORK;
    init_done_ = true;
	return OK;
}
void ModeManager::DeInit(){
    if(!init_done_)return;
    if(prefix_ != NULL){
        free(prefix_);
        free(suffix_);
        prefix_ = NULL;
        suffix_ = NULL;
    }
/* 4.Deinit uart */
    /* for(int i = 0;i < TTYUL_NUM;i++){
        if(ttyUL_[i]){delete ttyUL_[i];}
    } */
/* 3.delete record replay */
    if(replay_){delete replay_;}
/* 2.delete fpga */
    if(input_){delete input_;}
/* 1.Deinit Nvme */
    for(int i=0;i<NCQ_NUM;i++){
        if(ncq_[i]){delete ncq_[i];}
    }
    init_done_ = false;
}

static volatile uint32_t *g_sysmon_vir = NULL;
static int SysmonInit(void)
{
    if (g_sysmon_vir != NULL)
        return 0;

    int *p = MapAddrPhy2Vir(0xffa50000, 0x1000);
    if (p == NULL) {
        printf("Sysmon MapAddrPhy2Vir(0x%lx) failed\n", 0xffa50000);
        return -1;
    }

    g_sysmon_vir = (volatile uint32_t *)p;
    return 0;
}
// 和你 awk 脚本同样的转换公式
static float RawToTemp(uint32_t raw)
{
    float v = (float)raw / 65536.0f;
    float temp = v / 0.00196342531f - 280.23f;
    return temp;
}
// 读取 PS 温度（°C）
float ReadPsTemperature(void)
{
    if (SysmonInit() != 0)
        return -273.15f;  // 明显错误值

    uint32_t raw = g_sysmon_vir[0x800 / 4];
    return RawToTemp(raw);
}

// 读取 PL 温度（°C）
float ReadPlTemperature(void)
{
    if (SysmonInit() != 0)
        return -273.15f;

    uint32_t raw = g_sysmon_vir[0xc00 / 4];
    return RawToTemp(raw);
}

unsigned int ModeManager::Get_work_state(){
    return port_state_;
}

int ModeManager::execCmdUseGetline(const char *cmd, char *result_buf)
{
    FILE *pipe = popen(cmd, "r");
    if (!pipe){
        printf("popen error\n");
        return -1;
    }
    int ret = 0;
    fgets(result_buf, 96, pipe);
    // printf("buf: %s\n", result_buf);
    pclose(pipe);
    return 0;
}

int ModeManager::CreateFile(int type,char *path){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    /* path 路径是否需要做限制判断？ */
    if((memcmp(path,FILESYSTEM_ROOT,20) != 0) && (strlen(path)>21)){
        log("path is not filesystem root path");
        return -1;
    }
    char result_buf[96] = {0};
    char cmd[1050] = {0};
    if(type == FILE_TYPE){
        sprintf(cmd,"touch %s",path);
    } else if(type == DIR_TYPE){
        sprintf(cmd,"mkdir -p %s",path);
    }
    /* system(cmd); */
    execCmdUseGetline(cmd,result_buf);
    sync();
    if(result_buf[0] != 0){
        log("Create file error!");
        return -1;
    }
    return 0;
}

int ModeManager::DeleteFile(int type,char *path){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    /* path 路径是否需要做限制判断？ */
    if((memcmp(path,FILESYSTEM_ROOT,sizeof(FILESYSTEM_ROOT)-1) != 0) && (strlen(path)>10)){
        log("path is not filesystem root path: %s",path);
        return -1;
    }
    /* 耗时测试 */
    timespec start ={0},end ={0},t_start ={0},t_end ={0};
    clock_gettime(CLOCK_REALTIME,&start);
    if(type == FILE_TYPE){
        return -1;
        /* TODO 删除文件，bd回收,由于单个文件删除释放的bd号不连续，暂时不能文件删除 */
        /* filesystem_delete_nvme_file(path); */
    } else if(type == DIR_TYPE){
        /* TODO 删除目录，bd回收 */
        memset(bd_map,0,BD_COUNT);
        filesystem_delete_nvme_dir(path,0,bd_map);
        filesystem_add_bd_map_to_list(bd_map,BD_COUNT);
    }
    clock_gettime(CLOCK_REALTIME,&end);
    log("filesystem_delete_nvme_dir:%ld ",diff_timespec(&end,&start));
    /* save_count_inc(); */
    clock_gettime(CLOCK_REALTIME,&start);
    /* save_free_bd_info(); */
    start_save_free_bd_info();
    clock_gettime(CLOCK_REALTIME,&end);
    log("save_free_bd_info used time:%ld ",diff_timespec(&end,&start));
    char result_buf[96] = {0};
    char cmd[530] = {0};
    if((memcmp(path,FILESYSTEM_ROOT,20) == 0) && (strlen(path)>20)){
        sprintf(cmd,"rm -rf %s",path);
    }else if((memcmp(path,FILESYSTEM_ROOT,20) == 0) && (strlen(path) == 20)){
        sprintf(cmd,"rm -rf %s/*",FILESYSTEM_ROOT);
    }
    log("%s",cmd);
    execCmdUseGetline(cmd,result_buf);
    sync();
    if(result_buf[0] != 0){
        log("Delete file error!");
        return -1;
    }
    return 0;
}

int ModeManager::RenameFile(int type,char *old_path,char *newpath){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    /* path 路径是否需要做限制判断？ */
    if((memcmp(old_path,FILESYSTEM_ROOT,20) != 0) && (strlen(old_path)>21)){
        log("path is not filesystem root path");
        return -1;
    }

    int ret = rename(old_path,newpath);
    sync();
    if(ret != 0){
        log("rename error ! cheack path");
        return -1;
    }
    return 0;
}

int ModeManager::GetFileList(){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    write_dirent_struct_file(FILESYSTEM_ROOT,BD_COUNT);
    return 0;
}

int ModeManager::StartRecord(int channel,char *file_path){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if(file_path == NULL){
        log("StartRecord file_path is NULL");
        return -1;
    }
    const size_t root_len = strlen(FILESYSTEM_ROOT);
    if((strncmp(file_path, FILESYSTEM_ROOT, root_len) != 0) ||
       ((file_path[root_len] != '\0') && (file_path[root_len] != '/'))){
        log("StartRecord file_path is outside filesystem root:%s", file_path);
        return -1;
    }
    if(((port_state_ & RECORD_WORK) == RECORD_WORK)
        || ((port_state_ & REPLAY_WORK) == REPLAY_WORK)){
        return -1;
    }
    int ret = 0;
    struct timeval tv;
    struct timezone tz;
    const size_t path_buf_size = 512;
    char *base_temp_path = (char *)malloc(path_buf_size);
    char *record_dir = (char *)malloc(path_buf_size);
    char *temp_path = (char *)malloc(path_buf_size);
    if((base_temp_path == NULL) || (record_dir == NULL) || (temp_path == NULL)){
        log("StartRecord malloc failed");
        free(base_temp_path);
        free(record_dir);
        free(temp_path);
        return -1;
    }
    record_channel_ = (unsigned int)channel;
    /* 多个通道同时采集nvme进行一次复位 */
    for(int i=0;i<4;i++){
        ncq_[i]->Reset(0);
        ncq_[i]->WriteCountReset(0);
        ncq_[i]->ReadCountReset(0);
    }
    gettimeofday(&tv , &tz);
    time_t tNow = tv.tv_sec;
    struct tm tmNow;
    if(localtime_r(&tNow, &tmNow) == NULL){
        log("StartRecord get local time failed");
        free(base_temp_path);
        free(record_dir);
        free(temp_path);
        return -1;
    }
    int path_len = snprintf(base_temp_path,path_buf_size,"%s%04d_%02d_%02d_%02d_%02d_%02d",
                            file_path,tmNow.tm_year+1900,tmNow.tm_mon+1,tmNow.tm_mday,
                            tmNow.tm_hour,tmNow.tm_min,tmNow.tm_sec);
    if((path_len < 0) || ((size_t)path_len >= path_buf_size)){
        log("record dir path is too long");
        free(base_temp_path);
        free(record_dir);
        free(temp_path);
        return -1;
    }

    bool dir_created = false;
    uint64_t record_id = 0;
    for(int attempt = 0; attempt < 100; ++attempt){
        if(ReserveNextRecordId(&record_id) != 0){
            break;
        }

        path_len = snprintf(record_dir,path_buf_size,"%s_%010llu",base_temp_path,
                            static_cast<unsigned long long>(record_id));
        if((path_len < 0) || ((size_t)path_len >= path_buf_size)){
            log("record dir path is too long after adding record id");
            break;
        }

        if(mkdir(record_dir,0755) == 0){
            dir_created = true;
            break;
        }
        if(errno != EEXIST){
            log("mkdir record dir failed: %s errno:%d",record_dir,errno);
            break;
        }
        log("record dir already exists, reserve next id: %s",record_dir);
    }

    if(!dir_created){
        free(base_temp_path);
        free(record_dir);
        free(temp_path);
        return -1;
    }
    log("StartRecord create dir:%s record_id:%llu",record_dir,
        static_cast<unsigned long long>(record_id));
    for(int i=0; i < record_num ; i++){
        write_fd_[i] = -1;
        if((record_channel_>>i)&1){
            /* sprintf(temp_path,"%s/%s%d%s",record_dir,prefix_,i,suffix_); */
            if(prefix_ != NULL){
                if(suffix_ != NULL){
                    snprintf(temp_path,path_buf_size,"%s/%s%d%s",record_dir,prefix_,i,suffix_);
                }else{
                    snprintf(temp_path,path_buf_size,"%s/%s%d",record_dir,prefix_,i);
                }
            }else if(suffix_ != NULL){
                if(prefix_ != NULL){
                    snprintf(temp_path,path_buf_size,"%s/%s%d%s",record_dir,prefix_,i,suffix_);
                }else{
                    snprintf(temp_path,path_buf_size,"%s/%d%s",record_dir,i,suffix_);
                }
            }else{
                snprintf(temp_path,path_buf_size,"%s/%d",record_dir,i);
            }
            /* CreateFile(FILE_TYPE,temp_path); */
            write_fd_[i] = filesystem_open_file(temp_path,ZMFS_WRITE_FILE);
            log(" StartRecord : channel:%d file_path:%s", i, temp_path);
            /* TODO 判断线程是否已经开始工作？ */
            if( !record_[i]->Get_Record_thread_is_alive() ){
                ret = record_[i]->Start(-1);                /* 在start函数中 dma软复位，启动dma程序 */  /* 启动线程OneFileProc */
            }
            record_[i]->Set_record_flag_(write_fd_[i]);
        }
    }
    free(temp_path);
    temp_path = NULL;
    free(record_dir);
    record_dir = NULL;
    free(base_temp_path);
    base_temp_path = NULL;
    port_state_ |= RECORD_WORK;
    return ret;
}

int ModeManager::StopRecord(int channel,char *file_path) {
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if((port_state_ & RECORD_WORK) != RECORD_WORK){
        log("error port_state_:%d",port_state_);
        return FAIL;
    }
    log("record_channel_:0x%x channel:0x%x",record_channel_,channel);
    for(int i=0; i < record_num ; i++){
        record_[i]->Stop();
    }
    for(int i=0; i < record_num ; i++){
        record_[i]->is_Stop();
        filesystem_sync_file(write_fd_[i],1);
        write_fd_[i] = -1;
    }
    sync();
    /* 待测试 */
    /* save_count_inc(); */
    /* save_free_bd_info(); */
    start_save_free_bd_info();
    /* sync(); */
    port_state_ &= ~(RECORD_WORK);
	return OK;
}

int ModeManager::Set_Replay_size(int size){
    if(size < 0){
        log("set replay size invalid: %dMB", size);
        return -1;
    }
    if((size % 4) != 0){
        log("set replay size is %dMB, round down to 4MB aligned",size);
    }
    unsigned int capacity = (unsigned int)size/4;
    if(capacity == 0){
        replay_size_bd_req_ = 0xFFFFFFFF;
    }else{
        replay_size_bd_req_ = capacity;
    }
    replay_->Set_Replay_Size(replay_size_bd_req_);
    return 0;
}

int ModeManager::StartReplay(int channel, char *file_path, unsigned int offset_mb){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    /* if(((port_state_ & REPLAY_WORK) ==  REPLAY_WORK)
        || ((port_state_ & RECORD_WORK) ==  RECORD_WORK)){ */
    /* channel 没有使用到 */
    if(port_state_ != NO_WORK){
        log("error port_state_:%d",port_state_);
        return FAIL;
    }
    /* channel 没有使用到 */

    for(int i=0;i<4;i++){
        ncq_[i]->Reset(0);
        ncq_[i]->WriteCountReset(0);
        ncq_[i]->ReadCountReset(0);
    }
    read_fd_ = filesystem_open_file(file_path,ZMFS_READ_FILE);
    if(read_fd_ < 0){
        log("file_path open error ,cheack the path!");
        /* 事件通道发送 */
        return FAIL;
    }
    unsigned int start_bd_index = offset_mb / 4;
    if((offset_mb % 4) != 0){
        log("offset_mb:%u is not aligned to 4MB, round down to bd index:%u", offset_mb, start_bd_index);
    }
    unsigned int file_bd_count = filesystem_get_file_bd_count(read_fd_);
    if(start_bd_index >= file_bd_count){
        log("start replay offset out of range, offset_mb:%u start_bd_index:%u file_bd_count:%u",
            offset_mb, start_bd_index, file_bd_count);
        filesystem_sync_file(read_fd_,1);
        read_fd_ = -1;
        return FAIL;
    }
    if(filesystem_set_read_offset(read_fd_, start_bd_index) != 0){
        log("set replay read offset failed, offset_mb:%u bd_index:%u", offset_mb, start_bd_index);
        filesystem_sync_file(read_fd_,1);
        read_fd_ = -1;
        return FAIL;
    }
    unsigned int available_bd = file_bd_count - start_bd_index;
    unsigned int effective_bd = replay_size_bd_req_;
    if((effective_bd == 0xFFFFFFFF) || (effective_bd > available_bd)){
        effective_bd = available_bd;
    }
    replay_->Set_Replay_Size(effective_bd);
    log("StartReplay: file_path:%s offset_mb:%u start_bd_index:%u replay_size_bd:%u replay_size_mb:%u",
        file_path,offset_mb,start_bd_index,effective_bd,effective_bd*4);

    int start_ret = replay_->Start(read_fd_);
    if(start_ret != OK){
        log("replay thread start failed, ret:%d", start_ret);
        filesystem_sync_file(read_fd_,1);
        read_fd_ = -1;
        return FAIL;
    }
    replay_->Set_Replay_Flag(1);

    port_state_ |= REPLAY_WORK;
    return 0;
}

int ModeManager::StartFiberReplay(int channel, char *file_path, unsigned int offset_mb, unsigned int replay_size_mb){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if(port_state_ != NO_WORK){
        log("error port_state_:%d",port_state_);
        return FAIL;
    }
    for(int i=0;i<4;i++){
        ncq_[i]->Reset(0);
        ncq_[i]->WriteCountReset(0);
        ncq_[i]->ReadCountReset(0);
    }
    read_fd_ = filesystem_open_file(file_path,ZMFS_READ_FILE);
    if(read_fd_ < 0){
        log("[fiber] file_path open error, path:%s", file_path);
        return FAIL;
    }
    unsigned int start_bd_index = offset_mb / 4;
    if((offset_mb % 4) != 0){
        log("[fiber] offset_mb:%u is not aligned to 4MB, round down to bd index:%u", offset_mb, start_bd_index);
    }
    unsigned int file_bd_count = filesystem_get_file_bd_count(read_fd_);
    if(start_bd_index >= file_bd_count){
        log("[fiber] start replay offset out of range, offset_mb:%u start_bd_index:%u file_bd_count:%u",
            offset_mb, start_bd_index, file_bd_count);
        filesystem_sync_file(read_fd_,1);
        read_fd_ = -1;
        return FAIL;
    }
    if(filesystem_set_read_offset(read_fd_, start_bd_index) != 0){
        log("[fiber] set replay read offset failed, offset_mb:%u bd_index:%u", offset_mb, start_bd_index);
        filesystem_sync_file(read_fd_,1);
        read_fd_ = -1;
        return FAIL;
    }
    unsigned int available_bd = file_bd_count - start_bd_index;
    unsigned int effective_bd = replay_size_bd_req_;
    if((effective_bd == 0xFFFFFFFF) || (effective_bd > available_bd)){
        effective_bd = available_bd;
    }
    replay_->Set_Replay_Size(effective_bd);
    log("StartFiberReplay: channel:0x%x file_path:%s offset_mb:%u start_bd_index:%u replay_size_bd:%u replay_size_mb:%u",
        channel, file_path, offset_mb, start_bd_index, effective_bd, effective_bd*4);
    int start_ret = replay_->Fiber_Start(read_fd_);
    if(start_ret != OK){
        log("fiber replay thread start failed, ret:%d", start_ret);
        filesystem_sync_file(read_fd_,1);
        read_fd_ = -1;
        return FAIL;
    }
    replay_->Set_Replay_Flag(1);
    port_state_ |= REPLAY_WORK;
    return 0;
}

void ModeManager::StopReplay(int channel){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if((port_state_ & REPLAY_WORK)!= REPLAY_WORK){
        log("error port_state_:%d",port_state_);
        return ;
    }
    replay_->Stop();
    filesystem_sync_file(read_fd_,1);
    read_fd_ = -1;
    /* 待测试 */
    /* save_count_inc(); */
    /* save_free_bd_info(); */
    /* sync(); */
    port_state_ &= ~(REPLAY_WORK);
}

int ModeManager::Set_Preview_channel(int channel){
    /* TODO */
    preview_->Set_preview_channel(channel);
    return 0;
}

int ModeManager::Start_Preview(){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    /* TODO */
    if((port_state_&PREVIEW_WORK) == PREVIEW_WORK){
        log("error port_state_:%d",port_state_);
        return -1;
    }
    int ret = 0;
    if((port_state_ == RECORD_WORK) || (port_state_ == NO_WORK)){
        log("now is record or no work");
        for(int i=0; i < record_num ; i++){
            /* 判断线程是否运行，放置多次云运行线程 */
            if( !record_[i]->Get_Record_thread_is_alive() ){
                ret = record_[i]->Start(-1);                /* 在start函数中 dma软复位，启动dma程序 */  /* 启动线程OneFileProc */
            }
        }
        preview_->Start();
    }else if(port_state_ == REPLAY_WORK){
        log("now is replay");
        replay_->Set_Preview_Flag(1);
    }
    port_state_ |= PREVIEW_WORK;
    return 0;
}

int ModeManager::Stop_Preview(){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if((port_state_&PREVIEW_WORK) != PREVIEW_WORK){
        log("error port_state_:%d",port_state_);
        return -1;
    }
    if((port_state_&RECORD_WORK) != RECORD_WORK){
        for(int i=0; i < record_num ; i++){
            if( record_[i]->Get_Record_thread_is_alive() ){
                record_[i]->Stop();
            }
        }
    }
    preview_->Stop();
    /* replay_->Set_Preview_Flag(0); */
    port_state_ &= ~(PREVIEW_WORK);
    return 0;
}

int ModeManager::Start_Preview_File(char *file_path){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    /* if(((port_state_&PREVIEW_WORK) == PREVIEW_WORK)
        || ((port_state_&RECORD_WORK) == RECORD_WORK)
        || ((port_state_&REPLAY_WORK) == REPLAY_WORK)){ */
    if(port_state_ != NO_WORK){
        log("error port_state_: 0x%x",port_state_);
        return -1;
    }
    if(file_path == NULL)return -1;
    preview_fd_ = -1;
    for(int i=0;i<4;i++){
        ncq_[i]->Reset(0);
        ncq_[i]->WriteCountReset(0);
        ncq_[i]->ReadCountReset(0);
    }
    preview_fd_ = filesystem_open_file(file_path,ZMFS_READ_FILE);
    if(preview_fd_ < 0){
        log("file_path open error ,cheack the path!");
        /* 事件通道发送 */
    }
    log("Start_Preview_File: file_path:%s ",file_path);

    replay_->Start(preview_fd_);
    replay_->Set_Preview_Flag(1);
    port_state_ |= PREVIEW_WORK;
    return 0;
}

int ModeManager::Stop_Preview_File(){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if((port_state_&PREVIEW_WORK) != PREVIEW_WORK){
        log("error port_state_:%d",port_state_);
        return -1;
    }
    if((port_state_&REPLAY_WORK) == REPLAY_WORK){
        replay_->Set_Preview_Flag(0);
        port_state_ &= ~(PREVIEW_WORK);
        return 0;
    }
    replay_->Set_Preview_Flag(0);
    replay_->Stop();
    filesystem_sync_file(preview_fd_,1);
    /* 待测试 */
    /* save_count_inc(); */
    /* save_free_bd_info(); */
    /* sync(); */
    port_state_ &= ~(PREVIEW_WORK);
    return 0;
}

int ModeManager::Format_NVME(){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if(port_state_){
        log("The device is running can't format!!!!!!!!!");
        return FORMAT_ERR_BUSY;
    }
    for(int i=0;i<4;i++){
        log("start format SSD[%d]",i);
        if((ncq_[i] == NULL) || (ncq_[i]->format_nvm(0) != OK)){
            log("format SSD[%d] failed",i);
            return FORMAT_ERR_NVME;
        }
    }
    for(int i=0;i<4;i++){
        log("check format SSD[%d]",i);
        if(ncq_[i]->format_nvm_check(0) != OK){
            log("check format SSD[%d] failed",i);
            return FORMAT_ERR_NVME;
        }
        SendEvent(event::EVENT_IFNO,event::FORMAT_RATE,"NVME is format %d/5",(i+1));
    }

    /* 先停止旧分配器，再清空全部录制元数据和 BD 状态。 */
    filesystem_deinit();
    if((ClearDirectoryContents(FILESYSTEM_ROOT) != 0) || (RemoveBdStateFiles() != 0)){
        log("clean record filesystem failed");
        int recover_ret = filesystem_init(BD_COUNT);
        if(recover_ret != OK){
            log("recover filesystem after clean failure failed:%d",recover_ret);
        }
        return FORMAT_ERR_CLEAN;
    }
    sync();

    bool is_empty = false;
    if((DirectoryIsEmpty(FILESYSTEM_ROOT, &is_empty) != 0) || !is_empty){
        log("record directory is not empty after clean");
        int recover_ret = filesystem_init(BD_COUNT);
        if(recover_ret != OK){
            log("recover filesystem after verify failure failed:%d",recover_ret);
        }
        return FORMAT_ERR_CLEAN;
    }

    int ret = filesystem_init(BD_COUNT);
    if(ret != 0){
        log("init filesystem error \n");
        return FORMAT_ERR_FS_INIT;
    }

    /* 只有格式化、目录清理和文件系统重建全部成功后才允许编号回到 1。 */
    if(ResetRecordSequence() != 0){
        return FORMAT_ERR_SEQUENCE;
    }

    SendEvent(event::EVENT_IFNO,event::FORMAT_RATE,"NVME is format 5/5");

    return OK;
}

int ModeManager::Set_file_name_prefix_suffix(char *name){
    MutexScopedLocker storage_locker(storage_operation_mutex_);
    if(name == NULL){
        log("set file name is NULL");
        free(prefix_);
        free(suffix_);
        prefix_ = NULL;
        suffix_ = NULL;
        return -1;
    }
    if(prefix_ == NULL){
        prefix_ = (char *)malloc(64);
        suffix_ = (char *)malloc(16);
        /* memset(prefix_,0,64);
        memset(suffix_,0,16); */
    }
    memset(prefix_,0,64);
    memset(suffix_,0,16);
    char *temp_prefix = NULL;
    char *temp_suffix = NULL;
    temp_prefix = strtok(name,"|");
    temp_suffix = strtok(NULL,"|");
    if((temp_prefix == NULL) && (temp_suffix == NULL)){
        log("error temp_prefix temp_suffix both NULL");
        return -1;
    }
    if((temp_prefix != NULL) && (temp_suffix == NULL)){
        if(!memcmp(name,"|",1)){
            log("this has no prefix_ only suffix_");
            memcpy(suffix_,temp_prefix,strlen(temp_prefix));
        }else{
            log("this has no suffix_ only prefix_");
            memcpy(prefix_,temp_prefix,strlen(temp_prefix));
        }
    }
    if((temp_prefix != NULL) && (temp_suffix != NULL)){
        log("temp_prefix :%s temp_suffix :%s",temp_prefix,temp_suffix);
        memcpy(prefix_,temp_prefix,strlen(temp_prefix));
        memcpy(suffix_,temp_suffix,strlen(temp_suffix));
    }

    string temp_prefix_str(prefix_),temp_suffix_str(suffix_);
    int ret = HardwareXml::GetInstance()->SetAttributeByString("/system/hardware/name_ruler_config", "prefix", temp_prefix_str);
    ret |= HardwareXml::GetInstance()->SetAttributeByString("/system/hardware/name_ruler_config", "suffix", temp_suffix_str);
    if(ret != 0){
        log("set file name error");
    }
    log("prefix:%s  suffix:%s", prefix_, suffix_);
    return 0;
}

#if 0
int ModeManager::UartWriteReg(int uartNum,int addr,int val)
{
    int ret = 0;
    if(uartNum > TTYUL_NUM)
    {
        log("Uart Number Error! Uart Number:%d",uartNum);
        return -1;
    }
    ttyUL_[uartNum-1]->Write_SelectData(200);
    ret = ttyUL_[uartNum-1]->Write_Reg(addr,val);

    return ret;
}

int ModeManager::UartReadReg(int uartNum,int addr)
{
    int value = 0;
    if(uartNum > TTYUL_NUM)
    {
        log("Uart Number Error! Uart Number:%d",uartNum);
        return -1;
    }
    ttyUL_[uartNum-1]->SelectData(500);
    value = ttyUL_[uartNum-1]->Read_Reg(addr);

    return value;
}
#endif



void ModeManager::LaunchReportTread(){
    thread_report_.Run(&ModeManager::ReportTread,this);
}
void ModeManager::CancalReportTread(){
    if(thread_report_.IsAlive()) {
		LOG_WARN("","CancalReportTread");
		thread_report_.Interrupt();
		thread_report_.Join();
	}
}

void ModeManager::ReportTread(Thread *report){
	timespec start ={0},end ={0};
    unsigned long  last_count = 0,     now_count = 0;
    unsigned long  last_read_count = 0,now_read_count = 0;
    int last_dma_count = 0;
    unsigned int now_dma_count[RECORD_NUM] = {0};
    unsigned int last_now_dma_count[RECORD_NUM] = {0};
    float speed = 0.0;
    int time_ms;

    int last_write_count = 0, now_write_count = 0;
    float min_speed = 7000.0;
    float one_sec_speed = 0.0;
    int one_sec_time_ms = 1000;
    timespec one_sec_start = {0};
    int one_sec_last_count;
    int times = 0;
    while (thread_report_.IsInterrupted() == false) {
        clock_gettime(CLOCK_REALTIME,&end);
		time_ms = (end.tv_sec -start.tv_sec)*1000 + (end.tv_nsec -start.tv_nsec)/1000000;
		memcpy(&start,&end,sizeof(timespec));
        if(( (port_state_&RECORD_WORK) == RECORD_WORK)){
            now_count = 0;/* ncq_[0]->WriteDoneCount(0); */
            speed = 8000.0*(float)(now_count - last_count)/(float)time_ms;
            times++;
            if((speed < min_speed) && (speed > 500.0)){
                min_speed = speed;
            }
            if(times == 2){
                for(int i=0;i<record_num;i++){
                    if((record_channel_>>i)&1){
                        now_dma_count[i] = record_[i]->GetDmaRecvCount();
                        now_write_count = 0;/* ncq_[0]->get_Write_count_num(0); */
                        //printf("now_dma_count:%d; last_now_dma_count:%d\n",now_dma_count[i],last_now_dma_count[i]);
                        float ps_temp = ReadPsTemperature();
                        float pl_temp = ReadPlTemperature();
                        printf("PS Temp: %.2f°C, PL Temp: %.2f°C\n\r",ps_temp, pl_temp);

                        one_sec_time_ms = (end.tv_sec -one_sec_start.tv_sec)*1000 + (end.tv_nsec -one_sec_start.tv_nsec)/1000000;
                        one_sec_speed = (4.0*1000.0*(float)(now_dma_count[i] - last_now_dma_count[i]))/(float)one_sec_time_ms;
                        one_sec_last_count = now_count;
                        
                        SendEvent(event::EVENT_IFNO,event::CHANNEL_SEND_BYTE,"Channel[%d] Record=%.1fGB;Speed=%.1fMB/s",i,(float)now_dma_count[i]*4.0/1024,one_sec_speed);/* 4/1000 */
                        times =0;
                        //printf("Channel[%d] Record=%.1fGB;Aver_Speed=%.1f one_sec_time_ms:%d\n",i,(float)now_dma_count[i]*4.0/1024,one_sec_speed,one_sec_time_ms);

                        min_speed = 7000.0;
                        last_now_dma_count[i] = now_dma_count[i];
                    }
                }
                memcpy(&one_sec_start,&end,sizeof(timespec));
            }

            last_count = now_count;


            // speed = 8000.0*(float)(now_dma_count - last_dma_count)/(float)time_ms;
            // SendEvent(event::EVENT_IFNO,event::CHANNEL_SEND_BYTE,"Record=%.1fGB;Speed=%.1fMB/s",(float)now_dma_count/125,speed);/* 4/1000 */
            // printf("Record=%.1fGB;Speed=%.1fMB/s",(float)now_dma_count/125,speed);
            // last_dma_count = now_dma_count;

        } else if( (port_state_ & REPLAY_WORK)== REPLAY_WORK) {
            now_read_count = ncq_[0]->ReadDoneCount(0);
            times++;
            if(times == 20){
                unsigned long replay_read_count = 0;
                if(now_read_count > 1024){
                    replay_read_count = now_read_count - 1024;
                }
                log("replay:%luMB",4*(replay_read_count/8));
                last_read_count = now_read_count;
                times = 0;
            }
        } else {
            last_count=0;now_count=0;
            last_read_count = 0;now_read_count=0;
            if(last_now_dma_count[0] != 0){
            for(int i=0;i<RECORD_NUM;i++){
                last_now_dma_count[i] = 0;
            }
            one_sec_start = {0};
            }
            times = 0;
        }
        //chrono::milliseconds(50)
        this_thread::sleep_for(chrono::milliseconds(500));
		/* this_thread::sleep_for(chrono::seconds(2)); */
    }
    if( port_state_ == RECORD_WORK ) {
        float speed = 0.0;
        SendEvent(event::EVENT_IFNO,event::CHANNEL_SEND_BYTE,"Record=%.1fGB;Speed=%.1fMB/s",(float)now_count/125,speed);
    }
    LOG_WARN("","ReportTread finished");
}

} /*namespace mode*/
