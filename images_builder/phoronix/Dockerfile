FROM debian:latest@sha256:0d01188e8dd0ac63bf155900fad49279131a876a1ea7fac917c62e87ccb2732d

RUN apt-get update && apt-get install git php-zip php php-dom coreutils iproute2 -y
RUN git clone https://github.com/phoronix-test-suite/phoronix-test-suite.git
RUN cd phoronix-test-suite && sh install-sh

#remove when dev done
RUN phoronix-test-suite batch-install nginx  compress-7zip  compress-zstd hashcat  build-linux-kernel rocksdb pgbench fio iperf  spark system/wireguard openssl npb system/libreoffice build-llvm  build-gcc

#no working libreoffice hashcat fio wireguard postgresql gimp

# add our test suit file
COPY pontalis-test-suite.xml /var/lib/phoronix-test-suite/test-suites/local/pontalis/suite-definition.xml

# need to install suit directly in future
RUN phoronix-test-suite install pontalis

# to add svt-av1
# RUN phoronix-test-suite batch-install svt-av1

COPY light.xml /var/lib/phoronix-test-suite/test-suites/local/light/suite-definition.xml

# setup the libvmi flood test suite
COPY libvmi_flood.xml /var/lib/phoronix-test-suite/test-suites/local/libvmi_flood/suite-definition.xml

# batch-benchmark config
COPY config.xml /etc/phoronix-test-suite.xml

#pre init ligh test
# RUN phoronix-test-suite batch-benchmark light

#### 
RUN apt-get install -y netcat-openbsd

RUN cat <<EOF > /init.sh
#!/bin/bash
mount -t tmpfs none /tmp
mkdir -p /tmp/pts
mount -t devpts devpts /tmp/pts
mkdir -p /dev/pts
mount -t devpts devpts /dev/pts
mount -t proc proc /proc
mkdir -p /dev/shm
mount -t tmpfs tmpfs /dev/shm
ln -sf /proc/self/fd /dev/fd

mount -t sysfs sysfs /sys
mount -t debugfs /sys/kernel/debug

ip link set dev lo up

ip link set up dev eth0
ip address add 10.0.0.2/24 dev eth0
ip route add default via 10.0.0.1 

######## 
echo "nameserver 152.77.1.22" > /etc/resolv.conf
export TERM=xterm

 phoronix-test-suite batch-benchmark light
#phoronix-test-suite batch-benchmark pontalis
# basename /var/lib/phoronix-test-suite/test-results/*|xargs phoronix-test-suite result-file-to-json
# cd /root
# ls
# tar  -cf - . | nc 10.0.0.1 1234
#
bash
EOF
RUN chmod a+x /init.sh




#npb never end + gccc? wireguard module needed
#gimp needed display ? to test

#spark error
#Exception in thread "main" java.lang.ExceptionInInitializerError                                                                                                                                                                                                                                                [9/1940]
#        at org.apache.spark.deploy.SparkSubmitArguments.$anonfun$loadEnvironmentArguments$3(SparkSubmitArguments.scala:157)
#        at scala.Option.orElse(Option.scala:447)
#        at org.apache.spark.deploy.SparkSubmitArguments.loadEnvironmentArguments(SparkSubmitArguments.scala:157)
#        at org.apache.spark.deploy.SparkSubmitArguments.<init>(SparkSubmitArguments.scala:115)
#        at org.apache.spark.deploy.SparkSubmit$$anon$2$$anon$3.<init>(SparkSubmit.scala:1029)
#        at org.apache.spark.deploy.SparkSubmit$$anon$2.parseArguments(SparkSubmit.scala:1029)
#        at org.apache.spark.deploy.SparkSubmit.doSubmit(SparkSubmit.scala:85)
#        at org.apache.spark.deploy.SparkSubmit$$anon$2.doSubmit(SparkSubmit.scala:1046)
#        at org.apache.spark.deploy.SparkSubmit$.main(SparkSubmit.scala:1055)
#        at org.apache.spark.deploy.SparkSubmit.main(SparkSubmit.scala)
#Caused by: java.net.UnknownHostException: (none): (none): Name or service not known
#        at java.base/java.net.InetAddress.getLocalHost(InetAddress.java:1936)
#        at org.apache.spark.util.Utils$.findLocalInetAddress(Utils.scala:1047)
#        at org.apache.spark.util.Utils$.localIpAddress$lzycompute(Utils.scala:1040)
#        at org.apache.spark.util.Utils$.localIpAddress(Utils.scala:1040)
#        at org.apache.spark.util.Utils$.$anonfun$localCanonicalHostName$1(Utils.scala:1097)
#        at scala.Option.getOrElse(Option.scala:189)
#        at org.apache.spark.util.Utils$.localCanonicalHostName(Utils.scala:1097)
#        at org.apache.spark.internal.config.package$.<init>(package.scala:1027)
#        at org.apache.spark.internal.config.package$.<clinit>(package.scala)
#        ... 10 more
#Caused by: java.net.UnknownHostException: (none): Name or service not known
#        at java.base/java.net.Inet6AddressImpl.lookupAllHostAddr(Native Method)
#        at java.base/java.net.Inet6AddressImpl.lookupAllHostAddr(Inet6AddressImpl.java:52)
#        at java.base/java.net.InetAddress$PlatformResolver.lookupByName(InetAddress.java:1211)
#        at java.base/java.net.InetAddress.getAddressesFromNameService(InetAddress.java:1828)
#        at java.base/java.net.InetAddress$NameServiceAddresses.get(InetAddress.java:1139)
#        at java.base/java.net.InetAddress.getAllByName0(InetAddress.java:1818)
#        at java.base/java.net.InetAddress.getLocalHost(InetAddress.java:1931)
#        ... 18 more
#Exception in thread "main" java.lang.ExceptionInInitializerError
#        at org.apache.spark.deploy.SparkSubmitArguments.$anonfun$loadEnvironmentArguments$3(SparkSubmitArguments.scala:157)
#        at scala.Option.orElse(Option.scala:447)
#        at org.apache.spark.deploy.SparkSubmitArguments.loadEnvironmentArguments(SparkSubmitArguments.scala:157)
#        at org.apache.spark.deploy.SparkSubmitArguments.<init>(SparkSubmitArguments.scala:115)
#        at org.apache.spark.deploy.SparkSubmit$$anon$2$$anon$3.<init>(SparkSubmit.scala:1029)
#        at org.apache.spark.deploy.SparkSubmit$$anon$2.parseArguments(SparkSubmit.scala:1029)
#        at org.apache.spark.deploy.SparkSubmit.doSubmit(SparkSubmit.scala:85)
#        at org.apache.spark.deploy.SparkSubmit$$anon$2.doSubmit(SparkSubmit.scala:1046)
#        at org.apache.spark.deploy.SparkSubmit$.main(SparkSubmit.scala:1055)
#        at org.apache.spark.deploy.SparkSubmit.main(SparkSubmit.scala)
#Caused by: java.net.UnknownHostException: (none): (none): Name or service not known
#        at java.base/java.net.InetAddress.getLocalHost(InetAddress.java:1936)
#        at org.apache.spark.util.Utils$.findLocalInetAddress(Utils.scala:1047)
#        at org.apache.spark.util.Utils$.localIpAddress$lzycompute(Utils.scala:1040)
#        at org.apache.spark.util.Utils$.localIpAddress(Utils.scala:1040)
#        at org.apache.spark.util.Utils$.$anonfun$localCanonicalHostName$1(Utils.scala:1097)
#        at scala.Option.getOrElse(Option.scala:189)
#        at org.apache.spark.util.Utils$.localCanonicalHostName(Utils.scala:1097)
#        at org.apache.spark.internal.config.package$.<init>(package.scala:1027)
#        at org.apache.spark.internal.config.package$.<clinit>(package.scala)
#        ... 10 more
#Caused by: java.net.UnknownHostException: (none): Name or service not known
#        at java.base/java.net.Inet6AddressImpl.lookupAllHostAddr(Native Method)
#        at java.base/java.net.Inet6AddressImpl.lookupAllHostAddr(Inet6AddressImpl.java:52)
#        at java.base/java.net.InetAddress$PlatformResolver.lookupByName(InetAddress.java:1211)
#        at java.base/java.net.InetAddress.getAddressesFromNameService(InetAddress.java:1828)
#        at java.base/java.net.InetAddress$NameServiceAddresses.get(InetAddress.java:1139)
#        at java.base/java.net.InetAddress.getAllByName0(InetAddress.java:1818)
#        at java.base/java.net.InetAddress.getLocalHost(InetAddress.java:1931)
#        ... 18 more
