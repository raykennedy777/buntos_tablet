#!/bin/bash
# run a root script (stdin) on the tablet through the Legion, over Wi-Fi.
# Each call has its own file: two calls can run at the same time.
exec ssh -o BatchMode=yes ray@192.168.31.59 'cd ~/tb375fc; exec ssh -i install_key -o IdentitiesOnly=yes -o BatchMode=yes -o ConnectTimeout=5 -o UserKnownHostsFile=known_hosts -o HostKeyAlias=172.16.42.1 root@192.168.31.202 "f=\$(mktemp /run/rt.XXXXXX); cat >\$f; bash \$f </dev/null; r=\$?; rm -f \$f; exit \$r"'
