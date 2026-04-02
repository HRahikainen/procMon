#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#define PROCMON_MEM_MIN_MB_DEFAULT 256
#define PROCMON_CPU_MAX_PERCENT_DEFAULT 90
#define PROCMON_POLLING_INTERVAL_S 5

struct Config
{
    int mem_min_threshold_MB;
    int cpu_max_threshold_percent;
    int polling_interval_s;
};

struct CPUStats
{
    unsigned long long t_user_mode;
    unsigned long long t_nice;
    unsigned long long t_system;
    unsigned long long t_idle;
    unsigned long long t_iowait;
    unsigned long long t_irq;
    unsigned long long t_softirq;
    unsigned long long t_steal;
    unsigned long long t_guest;
    unsigned long long t_guest_nice;
};

volatile sig_atomic_t keep_running = 1;

void shutdown_signal_handler(int signum)
{
    (void)signum;
    keep_running = 0;
}

void get_timestamp_str(char *buf, size_t len)
{
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (!t)
    {
        snprintf(buf, len, "[ERROR]");
        return;
    }
    strftime(buf, len, "[%Y-%m-%d %H:%M:%S]", t);
}

void print_usage(char **argv)
{
    printf("Usage: %s [--mem_min <min_available_mem>] [--cpu_max <max_cpu_usage_percent>] [-h]\n", argv[0]);
    printf("  --mem_min <min_available_mem>:     Minimum available memory alert threshold in MB (default: %d)\n", PROCMON_MEM_MIN_MB_DEFAULT);
    printf("  --cpu_max <max_cpu_usage_percent>: Max CPU usage percentage (default: %d)\n", PROCMON_CPU_MAX_PERCENT_DEFAULT);
    printf("  -h, --help:                        Show this help message\n");
}

int read_available_memory(long *available_mb)
{
    FILE *meminfo_file = fopen("/proc/meminfo", "r");
    if (!meminfo_file)
    {
        perror("Error opening /proc/meminfo");
        return -1;
    }

    char line[128];
    int found = 0;
    while (fgets(line, sizeof(line), meminfo_file))
    {
        if (strncmp(line, "MemAvailable:", 13) == 0)
        {
            long kb_val = 0; // according to man page is %lu, check range
            if (sscanf(line, "MemAvailable: %ld kB", &kb_val) == 1)
            {
                *available_mb = kb_val / 1024;
                found = 1;
                break;
            }
        }
    }

    fclose(meminfo_file);
    return found ? 0 : -1;
}

int read_cpu_stats(struct CPUStats *stats)
{
    FILE *cpu_stat_file = fopen("/proc/stat", "r");
    if (!cpu_stat_file)
    {
        perror("Error opening /proc/stat");
        return -1;
    }

    char line[128];
    int found = 0;
    if (fgets(line, sizeof(line), cpu_stat_file))
    {
        unsigned long long t_user_mode = 0;
        unsigned long long t_nice = 0;
        unsigned long long t_system = 0;
        unsigned long long t_idle = 0;
        unsigned long long t_iowait = 0;
        unsigned long long t_irq = 0;
        unsigned long long t_softirq = 0;
        unsigned long long t_steal = 0;
        unsigned long long t_guest = 0;
        unsigned long long t_guest_nice = 0;

        if (sscanf(line, "cpu  %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &t_user_mode, &t_nice, &t_system, &t_idle, &t_iowait, &t_irq, &t_softirq, &t_steal, &t_guest, &t_guest_nice) == 10)
        {
            stats->t_user_mode = t_user_mode;
            stats->t_nice = t_nice;
            stats->t_system = t_system;
            stats->t_idle = t_idle;
            stats->t_iowait = t_iowait;
            stats->t_irq = t_irq;
            stats->t_softirq = t_softirq;
            stats->t_steal = t_steal;
            stats->t_guest = t_guest;
            stats->t_guest_nice = t_guest_nice;
            found = 1;
        }
    }

    fclose(cpu_stat_file);
    return found ? 0 : -1;
}

double calc_avg_cpu_time_percentage(struct CPUStats prev, struct CPUStats curr)
{
    unsigned long long prev_idle = prev.t_idle + prev.t_iowait;
    unsigned long long curr_idle = curr.t_idle + curr.t_iowait;

    unsigned long long prev_total = prev.t_user_mode + prev.t_nice + prev.t_system + prev.t_idle +
                                    prev.t_iowait + prev.t_irq + prev.t_softirq + prev.t_steal;
    unsigned long long curr_total = curr.t_user_mode + curr.t_nice + curr.t_system + curr.t_idle +
                                    curr.t_iowait + curr.t_irq + curr.t_softirq + curr.t_steal;

    unsigned long long total_diff = curr_total - prev_total;
    unsigned long long idle_diff = curr_idle - prev_idle;

    if (total_diff == 0)
    {
        // Avoid division by zero
        return -1.0;
    }

    return (double)(total_diff - idle_diff) / (double)total_diff * 100.0;
}

void format_bytes(unsigned long long bytes, char *buf, size_t len)
{
    const unsigned long long kB = 1024ULL;
    const unsigned long long MB = 1024ULL * kB;
    const unsigned long long GB = 1024ULL * MB;

    if (bytes >= GB)
        snprintf(buf, len, "%.1fGB", (double)bytes / GB);
    else if (bytes >= MB)
        snprintf(buf, len, "%.1fMB", (double)bytes / MB);
    else if (bytes >= kB)
        snprintf(buf, len, "%.1fkB", (double)bytes / kB);
    else
        snprintf(buf, len, "%lluB", bytes);
}

int read_netif_stats(void)
{
    FILE *net_dev_file = fopen("/proc/net/dev", "r");
    if (!net_dev_file)
    {
        perror("Error opening /proc/net/dev");
        return -1;
    }

    // Exclude header rows (2)
    char line[512];

    while (fgets(line, sizeof(line), net_dev_file))
    {
        char *colon = strchr(line, ':');
        if (!colon)
        {
            continue;
        }

        *colon = '\0'; // Split the line at the colon
        char *iface_name = line;
        while (*iface_name == ' ')
        {
            iface_name++; // Trim leading spaces
        }

        unsigned long long rx = 0;
        unsigned long long tx = 0;
        // After the colon: RX bytes is field 1, TX bytes is field 9.
        // Skip 7 fields in between using %*u
        char *data_columns = colon + 1;

        if (sscanf(data_columns, "%llu %*u %*u %*u %*u %*u %*u %*u %llu", &rx, &tx) == 2)
        {
            char rx_buf[32];
            char tx_buf[32];
            format_bytes(rx, rx_buf, sizeof(rx_buf));
            format_bytes(tx, tx_buf, sizeof(tx_buf));
            printf(" %s_rx=%s %s_tx=%s", iface_name, rx_buf, iface_name, tx_buf);
        }
    }
    fclose(net_dev_file);
    return 0;
}

int app_main(struct Config config)
{
    struct sigaction sig_action = {0};
    sig_action.sa_handler = shutdown_signal_handler;
    sigemptyset(&sig_action.sa_mask);
    sig_action.sa_flags = 0;

    // Register SIGINT
    if (sigaction(SIGINT, &sig_action, NULL) == -1)
    {
        perror("Error setting up SIGINT handler");
        return 1;
    }

    // Register SIGTERM
    if (sigaction(SIGTERM, &sig_action, NULL) == -1)
    {
        perror("Error setting up SIGTERM handler");
        return 1;
    }

    struct CPUStats prev_cpu_stats;
    if (read_cpu_stats(&prev_cpu_stats))
    {
        fprintf(stderr, "Failed to get initial CPU snapshot\n");
    }

    while (keep_running)
    {
        unsigned int remaining_sleep = sleep(config.polling_interval_s);
        if (remaining_sleep > 0 && !keep_running)
        {
            break;
        }

        char ts[32];
        get_timestamp_str(ts, sizeof(ts));

        long mem_avail = 0;
        int mem_ok = (read_available_memory(&mem_avail) == 0);
        if (mem_ok)
        {
            if (mem_avail < config.mem_min_threshold_MB)
            {
                fprintf(stderr, "%s ALERT: Available memory (%ld MB) below threshold (%d MB)\n", ts, mem_avail, config.mem_min_threshold_MB);
            }
        }

        struct CPUStats curr_cpu_stats;
        double cpu_pct = -1.0;
        int cpu_ok = (read_cpu_stats(&curr_cpu_stats) == 0);
        if (cpu_ok)
        {
            cpu_pct = calc_avg_cpu_time_percentage(prev_cpu_stats, curr_cpu_stats);
            if (cpu_pct > config.cpu_max_threshold_percent)
            {
                fprintf(stderr, "%s ALERT: CPU usage (%.1f%%) above threshold (%d%%)\n", ts, cpu_pct, config.cpu_max_threshold_percent);
            }
            prev_cpu_stats = curr_cpu_stats;
        }

        // Print summary line
        printf("%s", ts);
        if (mem_ok)
        {
            printf(" mem_avail=%ldMB", mem_avail);
        }
        else
        {
            fprintf(stderr, "Failed to read memory metrics\n");
        }

        if (cpu_ok && cpu_pct >= 0)
        {
            printf(" cpu_avg=%.1f%%", cpu_pct);
        }
        else if (!cpu_ok)
        {
            fprintf(stderr, "Failed to read CPU metrics\n");
        }
        else
        {
            fprintf(stderr, "Failed to calculate CPU usage\n");
        }

        if (read_netif_stats() != 0)
        {
            fprintf(stderr, "Failed to read network metrics\n");
        }
        printf("\n");
        fflush(stdout);
    }

    puts("\nExiting gracefully...");
    return 0;
}

int main(int argc, char **argv)
{
    int c;
    int option_index = 0;
    const char *short_options = "h";
    struct option long_options[] =
        {
            {"help", no_argument, NULL, 'h'},
            {"mem_min", required_argument, NULL, 'm'},
            {"cpu_max", required_argument, NULL, 'c'},
            {0, 0, 0, 0}};
    struct Config config = {PROCMON_MEM_MIN_MB_DEFAULT, PROCMON_CPU_MAX_PERCENT_DEFAULT, PROCMON_POLLING_INTERVAL_S};

    while ((c = getopt_long(argc, argv, short_options, long_options, &option_index)) != -1)
    {
        switch (c)
        {
        case 'm':
            printf("option --mem_min with value %s\n", optarg);
            int mem_min_threshold_MB = atoi(optarg);
            if (mem_min_threshold_MB > 0)
            {
                config.mem_min_threshold_MB = mem_min_threshold_MB;
            }
            break;

        case 'c':
            printf("option --cpu_max with value %s\n", optarg);
            int cpu_max_threshold_percent = atoi(optarg);
            if (cpu_max_threshold_percent > 0 && cpu_max_threshold_percent <= 100)
            {
                config.cpu_max_threshold_percent = cpu_max_threshold_percent;
            }
            break;

        case 'h': // fallthrough
        default:
            print_usage(argv);
            break;
        }
    }

    return app_main(config);
}
