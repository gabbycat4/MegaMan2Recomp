#!/bin/bash
# sumall.sh BIN EASE DIR... -> totals over all pieces
BIN=$1; E=$2; shift 2
for d in "$@"; do for o in $d/segment-*.oam; do GH_EASE=$E GH_SUM=1 $BIN $o ${o%.oam}.scroll; done; done | awk '{a+=$3;b+=$5;c+=$7;d+=$11;e+=$13;f+=$15;g+=$17} END{printf "scenery pics %d frozen %d back %d | sprite pics %d frozen %d back %d big %d\n",a,b,c,d,e,f,g}'
