#
# SpinFS hot/cold workload.
#
# Build with ENABLE_SPINFS_HOTCOLD_PREALLOC=1 to make fileset preallocation
# place hot files across archive windows. Runtime access is driven by
# cvar-hotcold: 90% random hot-file reads and 10% sequential cold-file reads.
#

set $dir=/mnt/spinfs
set $cached=false
set $meandirwidth=1024
set $nthreads=1
set $nfiles=1024
set $filesize=1g
set $iosize=64k

set $fileidx=cvar(type=cvar-hotcold,parameters=entries:1024;hotpct:10)

define fileset name=spinfsfiles,
    path=$dir,
    size=$filesize,
    entries=$nfiles,
    dirwidth=$meandirwidth,
    prealloc=100,
    cached=$cached

define process name=spinfs-reader,instances=1 {
  thread name=reader,memsize=100m,instances=$nthreads {
    flowop read name="read",fd=1,iosize=$iosize
    flowop closefile name="close",fd=1
  }
}

run 1200
