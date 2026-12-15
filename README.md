# Motor Temperature & Speed Monitoring

Completed and tested as a Linux simulation. This academic C project uses POSIX threads to monitor simulated temperature and RPM, detect unsafe conditions, and simulate an automatic shutdown.

[Read the project report (PDF)](QNX_Motor_Thermal_Safety_Final_Report.pdf)

[View the C source](motor_thermal_safety.c)

## Run on Linux

```sh
gcc -std=c11 -Wall -Wextra -pthread motor_thermal_safety.c -o motor_monitor
./motor_monitor normal
./motor_monitor overheat
```

Each run writes `motor_data.csv`, replacing the previous run’s log. The motor stop and fan output are simulated.
