#ifndef __FILE_H_
#define __FILE_H_

#include <sys/types.h>
#include <sys/stat.h>
#include "common.h"
#include "logger.h"
class File {
	public:
		enum{READ=1,WRITE=2,CREATE=4,APPEND=8};
		File(){ fp_=nullptr; }
		virtual ~File(){}
		bool Open(const char * filePath, int mode) {
			Close();
			char flags[5]={0};
			char * p = flags;
			if(mode&READ) {
				*(p++) = 'r';	
			}
			if(mode&WRITE) {
				*(p++) = 'a';
			}
			*(p++) = 'b' ;
			if(mode&CREATE) {
				*(p++) = '+' ;
			}
			fp_ = fopen(filePath,flags);
			if(fp_==nullptr) {
				log("filename not exist......") return 0;
			}
			return fp_ != NULL ;
		}
		long int GetLength() {
			long int current = ftell(fp_); fseek(fp_,0,SEEK_END); // 保存原来位置
			long int length = ftell(fp_);  fseek(fp_,current,SEEK_SET);// 放回原来位置
			return length;
	    }
		int Read(void * buffer,int size) { return fread(buffer,1,size,fp_); }
		int Write(const void * buffer,int size){ return fwrite(buffer,1,size,fp_); }
		bool SeekTo(int offset){ return (fseek(fp_,offset,SEEK_SET) == 0); }
		bool SeekToEnd(){ return (fseek(fp_,0,SEEK_END) == 0 ); }
		void Close(){ if(fp_){ fclose(fp_);fp_=NULL; } }
		static bool Exists(const char * filePath){ struct stat s;return (stat(filePath,&s)==0); }
		static bool Delete(const char * filePath){ return remove(filePath)==0; }
		static bool CreateDirectory(const char * filePath){ return true; }// 比较麻烦，暂时不实现，用到的时候再看
		static bool Rename(const char * oldName,const char * newName){ return rename(oldName,newName)==0; }
		static bool Move(const char * exists,const char * to){ return true; } // no use.
	private:
		FILE * fp_;	
};

class FileStream {
    public:
        FileStream(){ is_opened_=false;file_size_=0;offset_=0; }
		FileStream(const char * file_path){ is_opened_=false;file_size_=0;
		    is_opened_ = bin_file_.Open(file_path,File::READ); if(is_opened_) {
				file_size_ = bin_file_.GetLength();log("open %s ok.",file_path);
			} else {
				log("open %s fail.",file_path);
			}
		}
		bool Open(const char * file_path) { // 和拷贝构造不一起用。
            		is_opened_ = bin_file_.Open(file_path,File::READ);
			if(is_opened_) {
				file_size_ = bin_file_.GetLength();
				log("open %s ok.",file_path);return true;
			} else {
				log("open %s fail.",file_path);return false;
			}
		}
		int ReadStreamCycle(char * dest,int size){ 
			if(!is_opened_)return -1;
			char * current = dest ; int left_size=size;
			while( left_size > 0 ) {
				if( offset_+left_size <= file_size_ ) {
					bin_file_.Read((void*)current,left_size);
					offset_+=left_size;
					if(offset_==file_size_){
						offset_=0;bin_file_.SeekTo(0);  // 读完重头再读。
					}
					current += left_size ; left_size = 0 ;
				} else {
					bin_file_.Read((void*)current,file_size_-offset_);
					current += (file_size_ - offset_);
					left_size -= (file_size_-offset_);
					bin_file_.SeekTo(0); offset_ = 0; // 没读完，重头继续读。
				}
			}
		}
		int ReadStream(char * dest,int size){ 
			if(is_opened_) return -1;
			int ret = bin_file_.Read((void*)dest,size);
			offset_ += ret ;
			return ret ;
		}
		bool IsOpened(){ return is_opened_; }
		virtual ~FileStream(){ 
			if(is_opened_) {
				bin_file_.Close();
			} is_opened_ = false;
		}
    private:
        File bin_file_;
		bool is_opened_;
		long int file_size_;
		long int offset_; // 读取文件的偏移量 
};

#endif /* __FILE_H_ */