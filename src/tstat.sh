#!/system/bin/sh
P=$1
for t in /proc/$P/task/*; do
  c=$(cat $t/comm 2>/dev/null)
  w=$(cat $t/wchan 2>/dev/null)
  s=$(cat $t/stat 2>/dev/null | awk '{print $3}')
  echo "$s $w $c"
done
