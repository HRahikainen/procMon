#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <signal.h>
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

volatile sig_atomic_t keep_running = 1;

void shutdown_signal_handler(int signum)
{
    (void)signum;
    keep_running = 0;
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
            printf("%s_rx=%llu, %s_tx=%llu\n", iface_name, rx, iface_name, tx);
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

    while (keep_running)
    {
        unsigned int remaining_sleep = sleep(config.polling_interval_s);
        if (remaining_sleep > 0 && !keep_running)
        {
            break;
        }

        long mem_avail = 0;
        if (read_available_memory(&mem_avail) == 0)
        {
            if (mem_avail < config.mem_min_threshold_MB)
            {
                fprintf(stderr, "ALERT: Available memory (%ld MB) below threshold (%d MB)\n", mem_avail, config.mem_min_threshold_MB);
            }
            printf("mem_avail=%ldMB\n", mem_avail);
        }
        else
        {
            fprintf(stderr, "Failed to read memory metrics\n");
        }

        if (read_netif_stats())
        {
            fprintf(stderr, "Failed to read network metrics\n");
        }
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

    printf("Config:\n");
    printf("  mem_min_threshold_MB: %d\n", config.mem_min_threshold_MB);
    printf("  cpu_max_threshold_percent: %d\n", config.cpu_max_threshold_percent);
    printf("  polling_interval_s: %d\n", config.polling_interval_s);

    return app_main(config);
}
