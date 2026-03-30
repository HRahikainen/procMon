#include <stdio.h>
#include <stdlib.h>
#include <getopt.h>

#define PROCMON_MEM_MIN_MB_DEFAULT 256
#define PROCMON_CPU_MAX_PERCENT_DEFAULT 90
#define PROCMON_POLLING_INTERVAL_S 5

struct Config
{
    int mem_min_threshold_MB;
    int cpu_max_threshold_percent;
    int polling_interval_s;
};

void print_usage(char **argv)
{
    printf("Usage: %s [--mem_min <min_available_mem>] [--cpu_max <max_cpu_usage_percent>] [-h]\n", argv[0]);
    printf("  --mem_min <min_available_mem>:     Minimum available memory alert threshold in MB (default: %d)\n", PROCMON_MEM_MIN_MB_DEFAULT);
    printf("  --cpu_max <max_cpu_usage_percent>: Max CPU usage percentage (default: %d)\n", PROCMON_CPU_MAX_PERCENT_DEFAULT);
    printf("  -h, --help:                        Show this help message\n");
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

    return 0;
}
