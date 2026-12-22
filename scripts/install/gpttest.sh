set -e
cd ~/gpttest; T=31240192; rm -f disk.img; truncate -s $((T*4096)) disk.img
L=$(sudo losetup -b 4096 -f --show disk.img); trap 'sudo losetup -d $L' EXIT
python3 - > t.sfdisk <<'P'
print("label: gpt\ntable-length: 82\nfirst-lba: 8\nlast-lba: 31240183\nsector-size: 4096\n")
s=2048
for i in range(79):
    print(f"start={s}, size=1024, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=p{i+1}"); s+=1024
print(f"start=2803712, size={31170552-2803712}, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=userdata")
print("start=31170560, size=16384, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=mrdump")
print("start=31186944, size=4096, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name=flashinfo")
P
sudo sfdisk -q --no-reread --no-tell-kernel $L < t.sfdisk
sudo dd if=$L bs=4096 count=64 of=head.bin status=none; sudo dd if=$L bs=4096 skip=$((T-64)) count=64 of=tail.bin status=none
sudo sfdisk -d $L > before.txt
python3 -I ~/gptplan.py head.bin tail.bin $T new; . new/plan.env
W="sudo dd of=$L bs=4096 conv=notrunc,fsync status=none"
$W if=new/backup_entries.bin seek=$BACKUP_ENT; $W if=new/backup_header.bin seek=$((T-1))
$W if=new/primary_entries.bin seek=2; $W if=new/primary_header.bin seek=1
sudo sfdisk -V $L; sudo sgdisk -v $L | tail -5; sudo sfdisk -d $L > after.txt; diff before.txt after.txt | sed 's/uuid=[^,]*/uuid=X/' || true
echo "--- tamper"; printf '\1' | dd of=head.bin bs=1 seek=8300 conv=notrunc status=none; python3 -I ~/gptplan.py head.bin tail.bin $T new2 || echo "tamper stopped: ok"
