#ifndef __MODE_MAN_H_
#define __MODE_MAN_H_
#include "u_single.h"
#include "u_thread.h"
#include "n_event.h"
#include "m_ringbuf.h"
#include "m_replay.h"
#include "h_fpga.h"
#include "m_record.h"
#include "NvmeCmdQueue.h"
#include "h_sgdma.h"
#include "n_relink.h"
#include "duart.h"
#include "m_preview.h"
#include <cstdint>

namespace mode {
extern "C"{
#include "filesystem.h"
#include "my_tree.h"
}
#define EMMC_FTP_DIR    "/run/media/mmcblk0p2/"         /* 暂时，可远程FTP的文件夹 */
#define FILESYSTEM_ROOT "/run/media/mmcblk0p3"          /* nvme文件系统映射，保存nvme中存储的文件属性 */
#define APP_CONFIG_DIR  "/run/media/mmcblk0p4/"         /* 应用程序需要修改的配置文件，后续应用程序文件夹为只读权限 */

using namespace std;
using namespace network;

float ReadPlTemperature(void);
float ReadPsTemperature(void);

class ModeManager {
public:
    enum{CHANNEL_NUM=2,RECORD_NUM=8,REPLAY_NUM=1,TTYUL_NUM=2,NCQ_NUM=4};
    enum{NO_WORK = 0,RECORD_WORK = 0x1,REPLAY_WORK = 0x2,PREVIEW_WORK = 0x4,};
    enum{CREATE_FILE = 1,DELETE_FILE = 2,RENAME_FILE = 3,FILE_TYPE = 0xAA,DIR_TYPE = 0xBB};
    enum{
        FORMAT_ERR_BUSY = -1,
        FORMAT_ERR_NVME = -2,
        FORMAT_ERR_CLEAN = -3,
        FORMAT_ERR_FS_INIT = -4,
        FORMAT_ERR_SEQUENCE = -5,
    };
    virtual ~ModeManager();
    int Init();
    void DeInit();

    int StartRecord(int channel,char *file_path);
	int StopRecord(int channel,char *file_path);
	
    int Set_Replay_size(int size);
    int StartReplay(int channel, char *file_path, unsigned int offset_mb = 0);
    int StartFiberReplay(int channel, char *file_path, unsigned int offset_mb, unsigned int replay_size_mb);
	void StopReplay(int channel);

    int Set_Preview_channel(int channel);
    int Start_Preview();
    int Stop_Preview();
    int Start_Preview_File(char *file_path);
    int Stop_Preview_File();

    int Format_NVME();
    int Set_file_name_prefix_suffix(char *name);

    int UartWriteReg(int uartNum,int addr,int val);
    int UartReadReg(int uartNum,int val);
    int CreateFile(int type,char *path);
    int DeleteFile(int type,char *path);
    int RenameFile(int type,char *old_path,char *newpath);
    int GetFileList();

    unsigned int Get_work_state();

    void LaunchReportTread();
	void CancalReportTread();
    int GetSSDSize(){return ssd_size_; };
    int execCmdUseGetline(const char *cmd, char *result_buf);
private:
    void ReportTread(Thread *report);
    int LoadRecordSequence();
    int SaveRecordSequence(uint64_t next_id);
    int ReserveNextRecordId(uint64_t *record_id);
    int ResetRecordSequence();
    unsigned int BD_COUNT = 900*1024;
    int port_state_ = 0;
	int prp_size_ = 0;
    int write_fd_[RECORD_NUM] = {-1};
    int read_fd_  = -1;
    int preview_fd_ = -1;
    bool init_done_;
    unsigned char *bd_map = NULL;
    unsigned int record_channel_ = 0;
    char *prefix_ = NULL;
    char *suffix_ = NULL;
	Thread thread_report_;
    RecordChannel * record_[RECORD_NUM];
	ReplayChannel * replay_;
    PreviewChannel * preview_;
    Duart * ttyUL_[TTYUL_NUM];
    NvmeCmdQueue * ncq_[NCQ_NUM];
    hardware::InputInterface* input_;
    Relink * send_socket_;
    Relink * preview_socket_;

    int record_num = 0;
    int ssd_size_ = 0;
    unsigned int replay_size_bd_req_ = 0xFFFFFFFF;
    uint64_t next_record_id_ = 1;
    Mutex storage_operation_mutex_;
    DECLARE_SINGLETON(ModeManager)
};

} /* namespace mode */

#endif /* __MODE_MAN_H_ */
