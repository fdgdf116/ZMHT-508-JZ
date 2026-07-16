// 头文件 net_main.h 修改（仅新增端口标识成员）
#ifndef __NET_MAIN_H_
#define __NET_MAIN_H_

#include "n_cmd.h"
#include "n_tcp.h"
#include "u_thread.h"
#include "mode_man.h"
#include "h_fpga.h"
#include <iostream>
#include <string>
#define AI_PORT 9013
#define CMD_PORT 9009  // 新增：统一端口定义
#define START_STORE_PARAM  0x00U         // 启动参数
#define STOP_STORE_PARAM   0x01U         // 停止参数
#define FILE_PERMISSION 0644              // 文件权限

#define STORAGE_ROOT "/run/media/mmcblk0p2/"  // 存储根目录

#define BYTES_TO_MB(bytes) ((double)bytes / (1024 * 1024))

namespace network {
using namespace std;
using namespace hardware;
using namespace mode;



class NetServer {
public:
    NetServer();
    int Init(int port);  
    void DeInit();
private:
    typedef int (NetServer::*CallBack)(Request *);
    typedef struct {
        short index;
        CallBack func;
    }AnswerMapEntry;
    static AnswerMapEntry map_entry_[];

    TcpSocket * server_;
    TcpSocket * client_;
	unsigned char Is_Write_ = 0;
	unsigned char Is_Read_  = 0;
	int down_channel_;
    Thread thread_;
	/*EMMC相关*/
    static FILE* g_ai_store_fp;
    static bool g_is_storing;
    static pthread_mutex_t g_store_mutex;

    int current_port_;  // 新增：记录当前监听的端口
    void ServiceLoop(Thread * thread);
	void AIServiceLoop(Thread * thread);
	void ProcMessage(char * msg);
    void ProcAIMessage(char * msg);  // 新增：AI端口数据处理函数
	int SendResponse(Response *response);
	int SendResponse(ClassResponse *response);
	void ReportUnknowRequest(Request* request);
	void ReportAIUnknowRequest(Request* request);  // 新增：AI端口未知请求处理
	int UpdataTime(Request *request);						/* 0x102 */
	int SystemReboot(Request *request);						/* 0x103 */
	int Get_Device_Work_State(Request *request);			/* 0x104 */
    /* 1.系统命令 */
	int WriteFpgaRegister(Request *request);	/* 0x400 ok*/
	int ReadFpgaRegister(Request *request);		/* 0x401 ok*/
	/* 2.配置命令 */
	int PortSendControl(Request *request);
	int PortReplayControl(Request *request);
	int FiberReplayControl(Request *request);
	int Write_Nvme_Control(Request *request);	/* 0x200 ok */
	int Read_Nvme_Control(Request *request);	/* 0x201 */
	int Preview_Channel_Select(Request *request);	/* 0x202 */
	int Preview_Contol(Request *request);		/* 0x203 */
	int Preview_File(Request *request);			/* 0x204 */
	int Preview_Firb(Request *request);
	/* 3.文件命令 */
	int CreateFileOrDir(Request *request);		/* 0x300 */
	int DeleteFileOrDir(Request *request);		/* 0x301 */
	int RenameFileOrDir(Request *request);		/* 0x302 */
	int UploadFileList(Request *request);		/* 0x303 */
	int Format_NVME(Request *request);			/* 0x304 */
	int Set_File_Name_Ruler(Request *request);	/* 0x305 */

	/* 调试命令 */
	int UartWriteFpgaRegister(Request *request);	/* 0x402 ok*/
	int UartReadFpgaRegister(Request *request);		/* 0x403 ok*/

	/*EMMC相关指令*/
	int EMMCCreateFileOrDir(Request *request);		/* 0x500 */
	int EMMCDeleteFileOrDir(Request *request);		/* 0x501 */
	int EMMCRenameFileOrDir(Request *request);		/* 0x502 */
	int EMMCUploadFileList(Request *request);		/* 0x503 */

    /* AI端口专属处理函数 */
	int StartAIfile(Request *request);
	int StopAIfile(Request *request);
    int AIProcessData(Request *request);          /* AI端口通用数据处理 */

	/*遥测数据反馈*/
	int TelemetryFeedback(Request *request);
	int TelemetryTemperatureFeedback(Request *request);
	int VersionFeedback(Request *request);

	};

} /* namespace network */

#endif /* __NET_MAIN_H_ */
