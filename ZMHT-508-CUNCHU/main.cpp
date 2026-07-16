#include "net_main.h"
#include "mode_man.h"
#include "x_system.h"
#include <iostream>
#include "logger.h"
#include "common.h"
#include "x_info.h"
#include "net_debug.h"
#define ONLY_SOURCE

#define RECORD_CHANNEL      0x02                      // 录制通道：全通道使能
#define RECORD_FILE_PATH    "/run/media/mmcblk0p3//"
void prog_exit(int sig_no);
using namespace std;
using namespace mode;
using namespace network;
using namespace xml;

// #define ArmSoftwareVersion "ZMHT202203_VC1010R1010"

int main(int argc ,const char * argv[] ) {
    printf("Arm Software Version : %s \n",ArmSoftwareVersion);
    printf("Build Time:%s-%s \n",__DATE__,__TIME__);
    signal(SIGINT, prog_exit);
    ModeManager::GetInstance()->Init();

    /* char ip[100] = {0};char mac[100]={0};char cmd[512]={0};
    SystemConf::GetInstance()->GetMac(mac);
    SystemConf::GetInstance()->GetIp(ip);
    sprintf(cmd,"ifconfig eth0 hw ether %s",mac); */
    /* system(cmd);log("%s",cmd); */ /*set mac*/
    /* sprintf(cmd,"ifconfig eth0 %s up",ip); */
    /* system(cmd);log("%s",cmd); */ /*set ip*/
    /* system("sync"); */

    // uint8_t  channel  = RECORD_CHANNEL;
    // char*    file_name = const_cast<char*>(RECORD_FILE_PATH);
    // printf("[INFO] 启动数据录制：通道=0x%02X,存储路径=%s\n", channel, file_name);
    // ModeManager::GetInstance()->StartRecord(channel, file_name);
    NetServer * server = new NetServer();
    server->Init(CMD_PORT);
    /*AI板直接下传数据 */
    NetServer * AIserver = new NetServer();
    AIserver->Init(AI_PORT);
#if 1
    NetDebug *net_debug = new NetDebug();
    net_debug->Init();
#endif
    ModeManager::GetInstance()->LaunchReportTread();
    while(1)
    {
        sleep(10);
    }
	return 0;
}
void prog_exit(int sig_no){
    ModeManager::GetInstance()->StopRecord(0,NULL);
    ModeManager::GetInstance()->StopRecord(1,NULL);
    ModeManager::GetInstance()->CancalReportTread();
	ModeManager::GetInstance()->DeInit();
	exit(0);
}