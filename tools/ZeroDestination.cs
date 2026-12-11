// SPDX-License-Identifier: GPL-3.0-or-later
using System;
using System.Text;
using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class DSZeroDestination {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern SafeFileHandle CreateFile(string name,uint access,uint share,IntPtr security,uint disposition,uint flags,IntPtr template);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool DeviceIoControl(SafeFileHandle h,uint code,byte[] input,uint inLen,byte[] output,uint outLen,out uint got,IntPtr ov);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool WriteFile(SafeFileHandle h,byte[] b,uint n,out uint written,IntPtr ov);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool ReadFile(SafeFileHandle h,byte[] b,uint n,out uint read,IntPtr ov);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool SetFilePointerEx(SafeFileHandle h,long pos,out long actual,uint method);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool FlushFileBuffers(SafeFileHandle h);
    static void Require(bool b,string message){if(!b)throw new InvalidOperationException(message);}
    static void Native(bool b){if(!b)throw new Win32Exception(Marshal.GetLastWin32Error());}
    static byte[] Query(SafeFileHandle h,uint code,byte[] input,int capacity,int min){byte[] b=new byte[capacity];uint got;Native(DeviceIoControl(h,code,input,input==null?0:(uint)input.Length,b,(uint)b.Length,out got,IntPtr.Zero));Require(got>=min&&got<=b.Length,"Short device response");Array.Resize(ref b,(int)got);return b;}
    static void Verify(SafeFileHandle h,uint number,ulong size,string serial){
        byte[] d=Query(h,0x002d1080,null,12,12);Require(BitConverter.ToUInt32(d,0)==7&&BitConverter.ToUInt32(d,4)==number,"Physical device number mismatch");
        d=Query(h,0x0007405c,null,8,8);Require(BitConverter.ToUInt64(d,0)==size,"Physical size mismatch");
        d=Query(h,0x002d1400,new byte[12],65536,36);Require(BitConverter.ToUInt32(d,28)==7,"Not USB");
        uint at=BitConverter.ToUInt32(d,24);Require(at>=36&&at<d.Length,"Missing serial");int end=Array.IndexOf<byte>(d,0,(int)at);Require(end>(int)at,"Missing serial terminator");Require(String.Equals(Encoding.Default.GetString(d,(int)at,end-(int)at).Trim(),serial,StringComparison.Ordinal),"Physical serial mismatch");
        d=Query(h,0x00070050,null,65536,8);Require(BitConverter.ToUInt32(d,0)==2&&BitConverter.ToUInt32(d,4)==0,"Physical destination not unpartitioned RAW");
    }
    static void Rewind(SafeFileHandle h){long pos;Native(SetFilePointerEx(h,0,out pos,0));Require(pos==0,"Seek failed");}
    public static void Run(uint number,ulong size,string serial,uint sector){
        Require(!String.IsNullOrWhiteSpace(serial)&&size>0&&size<=Int64.MaxValue&&(sector==512||sector==4096)&&size%sector==0,"Invalid geometry or identity");
        using(SafeFileHandle h=CreateFile(@"\\.\PhysicalDrive"+number,0xc0000000,3,IntPtr.Zero,3,0x80000000,IntPtr.Zero)){
            Native(!h.IsInvalid);Verify(h,number,size,serial);byte[] buf=new byte[1024*1024];Rewind(h);
            for(int phase=0;phase<2;phase++){
                if(phase==1){Native(FlushFileBuffers(h));Verify(h,number,size,serial);Rewind(h);}
                int previous=-1;
                for(ulong off=0;off<size;){uint n=(uint)Math.Min((ulong)buf.Length,size-off),got;
                    if(phase==0){Native(WriteFile(h,buf,n,out got,IntPtr.Zero));Require(got==n,"Short write");}
                    else{Native(ReadFile(h,buf,n,out got,IntPtr.Zero));Require(got==n,"Short readback");for(int i=0;i<(int)n;i++)if(buf[i]!=0)throw new InvalidOperationException("Nonzero readback at offset "+(off+(ulong)i));}
                    off+=n;int pct=(int)(100.0*off/size);if(pct!=previous){Console.Write("\r{0}: {1}%   ",phase==0?"Zero overwrite":"Readback verification",pct);previous=pct;}
                }
                Console.WriteLine();
            }
            Console.WriteLine("All accessible bytes read back as zero before partitioning.");
        }
    }
}
