#ifndef __NET_DEBUG_H_
#define __NET_DEBUG_H_

#include "n_cmd.h"
#include "n_tcp.h"
#include "u_thread.h"
#include "mode_man.h"
#include "h_fpga.h"
#include <iostream>
#include <string>
#include <net/if.h>

namespace network {
using namespace std;
using namespace hardware;
using namespace mode;
#define GET_IP "Get Device IP Address"

class NetDebug {
public:
    NetDebug();
    int Init();
    void DeInit();
private:
    typedef int (NetDebug::*CallBack)(Request *);
    typedef struct {
        short index;
        CallBack func;
    }AnswerMapEntry;
    static AnswerMapEntry map_entry_[];

    TcpSocket * server_;
    TcpSocket * client_;
    void UDP_send_board_info(Thread *thread);
#if 0
    string down_filename_;
	int down_channel_;
#endif
	Thread thread_;
    Thread UDP_handle_thread_;
    void ServiceLoop(Thread * thread);
	void ProcMessage(char * msg);
	int SendResponse(Response *response);
	int SendResponse(ClassResponse *response);
	void ReportUnknowRequest(Request* request);
	/* 4.调试命令 */
	int WriteFpgaRegister(Request *request);	/* 0x400 ok*/
	int ReadFpgaRegister(Request *request);		/* 0x401 ok*/
#if 0
	int UartWriteFpgaRegister(Request *request);	/* 0x402 ok*/
	int UartReadFpgaRegister(Request *request);		/* 0x403 ok*/
#endif
};

} /* namespace network */

#endif /* __NET_DEBUG_H_ */