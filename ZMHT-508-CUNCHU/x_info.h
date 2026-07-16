#ifndef __STORAGE_INFO_H_
#define __STORAGE_INFO_H_
#include "u_single.h"
#include "inifile.h"
#include <functional>
#include <string>

namespace xml {
struct FileInfo{
	std::string name;
	int start;
	int end;
	std::string data;
	std::string time;
};

class StorageInfo {
public:
	virtual ~StorageInfo();
	int GetPartitionInfo(int channel, int *total, int *free, int *dirty);
	int GetFreeSize(int channel, int* size);
	int GetFreeBegin(int channel, int* begin);
	int GetFileNum(int channel, int* file_num);
	int GetFileInfo(int channel, int file_id, FileInfo* info);
	int ResetPartition();
	int ResetPartition(int channel);
	int AddFile(int channel, int id ,const char* name, int start, int end);
	int NewRecycilFile(int channel, const char* name, int start, int end);
	int CreatFileId(int channel);
	int DeleteFile(int file_id);
	int DeleteFile(int channel, int file_id);
	int RecycleFile(int channel, std::function<int(int, int, int)> handle);
	int Flush();
	std::string GetRecordMode();
	int SetRecordMode(std::string mode);
	int CreatUploadIni(const char* file_path);
	int UpdateFileList(int id);
	void DebugPrintInfo(int channel = 0);
private:
	utility::IniFile ini_;
	int disk_num_;
	DECLARE_SINGLETON(StorageInfo)
};

} /*namespace xml*/

#endif /* __STORAGE_INFO_H_ */
