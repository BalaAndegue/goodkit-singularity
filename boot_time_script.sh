#!/bin/bash
set -euo pipefail

# Get number of observers from argument (default to 1)
NUM_OBSERVERS=${1:-1}

# Clear the boot time results file
sudo rm -f /tmp/goodkit_firecracker_boot_time.txt

echo "Starting 100 Goodkit Firecracker boot time measurements with $NUM_OBSERVERS observer(s)..."

for i in {1..100}; do
    echo "Run $i/100"
    
    # Start firecracker in the background
    sudo ./no_api_run.sh > /dev/null 2>&1 &
    FC_PID=$!
    
    # Wait 3 seconds for boot to complete
    sleep 3
    
    # Kill the firecracker process
    sudo pkill -9 firecracker || true
    
    # Wait a moment for cleanup
    sleep 1
done

echo ""
echo "=== Boot Time Results ==="
cat /tmp/goodkit_firecracker_boot_time.txt

echo ""
echo "=== Target VM Statistics ==="
# Extract target boot times and calculate statistics (filter invalid values)
grep "^Target:" /tmp/goodkit_firecracker_boot_time.txt | \
    awk '{print $2}' | sed 's/µs//' | \
    awk '$1 ~ /^[0-9]+$/ && $1 < 10000000 {print $1}' | \
    sort -n | \
    awk '{
        values[NR]=$1; 
        sum+=$1; 
        sumsq+=$1*$1; 
        if(NR==1){min=max=$1}
        if($1<min)min=$1; 
        if($1>max)max=$1
    } 
    END {
        if(NR>0) {
            avg=sum/NR; 
            stddev=sqrt(sumsq/NR - (avg*avg));
            
            # Calculate percentiles
            p25_idx=int(NR*0.25);
            p50_idx=int(NR*0.50);
            p75_idx=int(NR*0.75);
            if(p25_idx<1)p25_idx=1;
            if(p50_idx<1)p50_idx=1;
            if(p75_idx<1)p75_idx=1;
            
            print "Runs: " NR;
            print "Average: " avg/1000 " ms (" avg " μs)";
            print "Median (P50): " values[p50_idx]/1000 " ms (" values[p50_idx] " μs)";
            print "P25: " values[p25_idx]/1000 " ms (" values[p25_idx] " μs)";
            print "P75: " values[p75_idx]/1000 " ms (" values[p75_idx] " μs)";
            print "Min: " min/1000 " ms (" min " μs)";
            print "Max: " max/1000 " ms (" max " μs)";
            print "StdDev: " stddev/1000 " ms (" stddev " μs)";
        } else {
            print "No valid data found";
        }
    }'

# Statistics per observer
for obs_num in $(seq 0 $((NUM_OBSERVERS - 1))); do
    echo ""
    echo "=== Observer_n°$obs_num Statistics ==="
    grep "^Observer_n°$obs_num:" /tmp/goodkit_firecracker_boot_time.txt | \
        awk '{print $2}' | sed 's/µs//' | \
        awk '$1 ~ /^[0-9]+$/ && $1 < 10000000 {print $1}' | \
        sort -n | \
        awk '{
            values[NR]=$1; 
            sum+=$1; 
            sumsq+=$1*$1; 
            if(NR==1){min=max=$1}
            if($1<min)min=$1; 
            if($1>max)max=$1
        } 
        END {
            if(NR>0) {
                avg=sum/NR; 
                stddev=sqrt(sumsq/NR - (avg*avg));
                
                # Calculate percentiles
                p25_idx=int(NR*0.25);
                p50_idx=int(NR*0.50);
                p75_idx=int(NR*0.75);
                if(p25_idx<1)p25_idx=1;
                if(p50_idx<1)p50_idx=1;
                if(p75_idx<1)p75_idx=1;
                
                print "Runs: " NR;
                print "Average: " avg/1000 " ms (" avg " μs)";
                print "Median (P50): " values[p50_idx]/1000 " ms (" values[p50_idx] " μs)";
                print "P25: " values[p25_idx]/1000 " ms (" values[p25_idx] " μs)";
                print "P75: " values[p75_idx]/1000 " ms (" values[p75_idx] " μs)";
                print "Min: " min/1000 " ms (" min " μs)";
                print "Max: " max/1000 " ms (" max " μs)";
                print "StdDev: " stddev/1000 " ms (" stddev " μs)";
            } else {
                print "No data found for this observer";
            }
        }'
done

echo ""
echo "=== All Observers Global Statistics ==="
# Extract all observer boot times and calculate global statistics (filter invalid values)
grep "^Observer_n°" /tmp/goodkit_firecracker_boot_time.txt | \
    awk '{print $2}' | sed 's/µs//' | \
    awk '$1 ~ /^[0-9]+$/ && $1 < 10000000 {print $1}' | \
    sort -n | \
    awk '{
        values[NR]=$1; 
        sum+=$1; 
        sumsq+=$1*$1; 
        if(NR==1){min=max=$1}
        if($1<min)min=$1; 
        if($1>max)max=$1
    } 
    END {
        avg=sum/NR; 
        stddev=sqrt(sumsq/NR - (avg*avg));
        
        # Calculate percentiles
        p25_idx=int(NR*0.25);
        p50_idx=int(NR*0.50);
        p75_idx=int(NR*0.75);
        if(p25_idx<1)p25_idx=1;
        if(p50_idx<1)p50_idx=1;
        if(p75_idx<1)p75_idx=1;
        
        print "Runs: " NR;
        print "Average: " avg/1000 " ms (" avg " μs)";
        print "Median (P50): " values[p50_idx]/1000 " ms (" values[p50_idx] " μs)";
        print "P25: " values[p25_idx]/1000 " ms (" values[p25_idx] " μs)";
        print "P75: " values[p75_idx]/1000 " ms (" values[p75_idx] " μs)";
        print "Min: " min/1000 " ms (" min " μs)";
        print "Max: " max/1000 " ms (" max " μs)";
        print "StdDev: " stddev/1000 " ms (" stddev " μs)";
    }'
