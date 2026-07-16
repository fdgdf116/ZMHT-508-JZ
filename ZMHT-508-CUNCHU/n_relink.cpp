#include "n_relink.h"
#include "common.h"
#include "logger.h"
#include <thread>
namespace network {

Relink::Relink(int port,const char* ip){
    ip_=ip;port_=port;server_=client_=nullptr;
}
Relink::~Relink(){

}
int Relink::Init() {
    is_interrupt_ = false;bool ret = false;
    if(server_)return 0;
	server_ = new TcpSocket();
    if(ip_==nullptr) {
        ret = server_->CreateServer(port_);
    } else {
        ret = server_->CreateServer(port_,ip_);
    }
    if( ret ) {
		log("create data server socket fail ret = %d!!!!!!", ret);
		return FAIL;
	}
    log("create data server success......port:%d",port_);
    return daemond_thread_.Run(&Relink::DaemodLoop,this);
}
void Relink::DeInit(){
    if(server_){server_->Close();delete server_;server_=nullptr;}
    daemond_thread_.Interrupt();daemond_thread_.Join();
}
bool Relink::IsActive(){
    if(client_)
		return client_->IsAlive();
	else
		return false;
}
int Relink::Send(const char* buf, int size){
    if( client_ ) {
		bool ret = client_->SendFully(buf, size);
		if(!ret) {
			log("-----------------2.client leaving...");
			client_->Close();client_ = nullptr;
			return FAIL;
		}
	}
	return OK;
}
void Relink::DaemodLoop(Thread * thread){
    while( !daemond_thread_.IsInterrupted() ){
		if(client_ == nullptr){
			if(!server_->IsConnected()){
                int ret = server_->CreateServer(port_);
                if ( ret ) {
                    log("create data server socket fail %d", ret);
                    std::this_thread::sleep_for (std::chrono::seconds(1));
    		        continue;
                }
                log("create data server ok......");
            }
			TcpSocket * client = server_->Accept(10);
			if(client) {
				log("-----------------accept data client......");
				client_ = client;
				client_->SetRecvTimeout(3000);
				client_->SetSendTimeout(3000);
				client_->set_keepalive(3, 120, 3);
				server_->Close();
			} else {
				log("2.data server no accept client connect request!!!!!!");
			}
			
		} else {
			if( !client_->IsAlive() ) {
				network::Exception::GetInstance()->SendSSDMsg();
				log("-----------------2.client leaving...");
				client_->Close();client_ = nullptr;
			}

		}
		std::this_thread::sleep_for(std::chrono::seconds(2));
	}
}

} /*namespace network*/