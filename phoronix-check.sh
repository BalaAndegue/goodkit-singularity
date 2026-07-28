set -eux

mkdir -p old
mv results old/$(date +"%y-%m-%d_%H:%M.%S")
mkdir -p results/raw
mkdir results/perturbation

echo --- BENCH perturbation ----

#command lunch observer:
cd firecracker-main
taskset -c 10-14 target/release/firecracker --no-api --config-file ../cfg.yml --no-seccomp &
echo firecracker lunched
cd ../results/perturbation
#get result 
echo waiting result:
nc -l 1234|tar -x

pkill firecracker
exit

