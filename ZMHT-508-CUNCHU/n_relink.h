#ifndef __RELINK_H_
#define __RELINK_H_
#include "u_thread.h"
#include "n_tcp.h"
#include "n_event.h"
#include <atomic>
namespace network {
using namespace std;
class Relink {
public:
    Relink(int port,const char* ip);
    virtual ~Relink();
    int Init();
	void DeInit();
	bool IsActive();
	int Send(const char* buf, int size);
private:
    const char * ip_;
    int port_;
    TcpSocket * server_;
    TcpSocket * client_;
	Thread daemond_thread_;
    atomic<bool> connected_;
	atomic<bool> is_interrupt_;
	void DaemodLoop(Thread * thread);
};

} /* namespace network */

#endif /* __RELINK_H_ */