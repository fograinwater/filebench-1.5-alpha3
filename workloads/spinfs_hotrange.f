#
# SpinFS hot-range workload.
#
# Build with ENABLE_SPINFS_HOTRANGE_PREALLOC=1 to keep preallocation in
# file-index order while selecting hot files as ranges. Runtime access is
# driven by cvar-hotrange: 90% hot-range reads and 10% sequential cold reads.
#

set $dir=/mnt/spinfs
set $cached=false
set $meandirwidth=1024
set $nthreads=4
set $nfiles=1024
set $filesize=1g
set $iosize=1m
set $runtime=60

set $fileidx=cvar(type=cvar-hotrange,parameters=entries:1024;hotpct:10;minrange:16;maxrange:64;seed:1)

define fileset name=spinfsfiles,path=$dir,size=$filesize,entries=$nfiles,dirwidth=$meandirwidth,prealloc=100,cached=$cached

define process name=spinfs-reader,instances=1
{
  thread name=reader,memsize=10m,instances=$nthreads
  {
    flowop openfile name=openfile1,filesetname=spinfsfiles,indexed=$fileidx,fd=1
    flowop read name=readfile1,fd=1,iosize=$iosize
    flowop closefile name=closefile1,fd=1
  }
}

run $runtime
