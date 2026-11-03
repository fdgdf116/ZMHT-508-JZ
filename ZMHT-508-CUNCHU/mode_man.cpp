#include "mode_man.h"
#include "h_fpga.h"
#include "x_hardware.h"
#include "x_info.h"
#define DATA_PORT 9010
namespace mode {
using namespace hardware;
IMPLEMENT_SINGLETON(ModeManager)

ModeManager::ModeManager(){
    init_done_=false;
    send_socket_ = nullptr;preview_socket_ = nullptr;
}
ModeManager::~ModeManager(){
    /* no */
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
    write_dirent_struct_file(FILESYSTEM_ROOT,BD_COUNT);
    return 0;
}

int ModeManager::StartRecord(int channel,char *file_path){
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
    struct tm* tmNow = localtime(&tNow);
    int path_len = snprintf(base_temp_path,path_buf_size,"%s%04d_%02d_%02d_%02d_%02d_%02d",file_path,tmNow->tm_year+1900,tmNow->tm_mon+1,tmNow->tm_mday,tmNow->tm_hour+8,tmNow->tm_min,tmNow->tm_sec);
    if((path_len < 0) || ((size_t)path_len >= path_buf_size)){
        log("record dir path is too long");
        free(base_temp_path);
        free(record_dir);
        free(temp_path);
        return -1;
    }

    unsigned int dir_suffix = 0;
    struct stat dir_stat;
    while(1){
        if(dir_suffix == 0){
            snprintf(record_dir,path_buf_size,"%s",base_temp_path);
        }else{
            snprintf(record_dir,path_buf_size,"%s_%u",base_temp_path,dir_suffix);
        }

        if(stat(record_dir,&dir_stat) != 0){
            if(errno == ENOENT){
                break;
            }
            log("stat record dir failed: %s, errno:%d",record_dir,errno);
            free(base_temp_path);
            free(record_dir);
            free(temp_path);
            return -1;
        }

        dir_suffix++;
        if(dir_suffix >= 10000){
            log("too many record dirs with same name: %s",base_temp_path);
            free(base_temp_path);
            free(record_dir);
            free(temp_path);
            return -1;
        }
    }
    CreateFile(DIR_TYPE,record_dir);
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
    int ret = -1;
    if(port_state_){
        log("The device is running can't format!!!!!!!!!");
        return -1;
    }
    for(int i=0;i<4;i++){
        log("start format SSD[%d]",i);
        ncq_[i]->format_nvm(0);
        /* SendEvent(event::EVENT_IFNO,event::FORMAT_RATE,"NVME is format %d/5",(i+1)); */
        /* 通过事件通道上传格式化进度？ */
    }
    for(int i=0;i<4;i++){
        log("check format SSD[%d]",i);
        ncq_[i]->format_nvm_check(0);
        SendEvent(event::EVENT_IFNO,event::FORMAT_RATE,"NVME is format %d/5",(i+1));
        /* 通过事件通道上传格式化进度？ */
    }
    /* filesystem 重新初始化 */
    filesystem_deinit();
    system("./Clean_NVME_Filesystem.sh");
    sleep(3);
    ret = filesystem_init(BD_COUNT);
    if(ret != 0){
        log("init filesystem error \n");
    }
    SendEvent(event::EVENT_IFNO,event::FORMAT_RATE,"NVME is format 5/5");

    return ret;
}

int ModeManager::Set_file_name_prefix_suffix(char *name){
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
