#!/bin/bash
# run the whole survey with tag $1, 4 processes
cd "$(dirname "$0")"; mkdir -p o/t46
T=$1
timeout 2400 python t46.py $T main tile00 tile01 tile02 tile03 tile04 set_colours > o/t46/log_${T}_1.txt 2>&1 &
timeout 2400 python t46.py $T tile10 tile11 tile12 tile13 tile14 set_config > o/t46/log_${T}_2.txt 2>&1 &
timeout 2400 python t46.py $T tile20 tile21 tile22 tile23 tile24 set_calib > o/t46/log_${T}_3.txt 2>&1 &
timeout 2400 python t46.py $T tile30 tile31 tile32 tile34 set_battery set_datetime > o/t46/log_${T}_4.txt 2>&1 &
wait
grep -h "shots\|Error\|Traceback" o/t46/log_${T}_*.txt
