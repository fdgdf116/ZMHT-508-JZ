#ifndef __FPGA_H_
#define __FPGA_H_
#include "u_single.h"
namespace hardware {

class FpgaMan{
public:
	void SystemReset();
	void PortReset();
	void RecvSendReset(int channel);
	void DmaRest();
	int GetVersion();
	void WriteFpga(int offset, int value);
	int ReadFpga(int offset);
private:
	int *fpga_base_vir_;
	DECLARE_SINGLETON(FpgaMan);
};
class InputInterface{
public:
	enum{CH_NUM = 2,};
	InputInterface(int* addr);
	~InputInterface(){}
	void Enable(bool onoff);
	void Enable(int channel, bool onoff);
	bool IsEnable(int channel);
	void SoftReset();
	void SetOtherReg(int channel);
private:
	int* input_base_;
};

int* FpgaRegMmap();
int* MapAddrPhy2Vir(unsigned long phy_addr, unsigned long size);
int UnMapAddrPhy2Vir(void* phy_addr, unsigned long size);

} /*namespace hardware*/

#endif /* __FPGA_H_ */