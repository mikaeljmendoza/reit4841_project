# REIT4841 Thesis: Soil Respiration Chamber
This is the git repository for thesis code

## WSL commands for flashing Raspberry Pico W (with serial output)
```
west build -p always -b rpi_pico/rp2040/w -S cdc-acm-console mycode/apps/pico -- -DCONFIG_USB_DEVICE_INITIALIZE_AT_BOOT=y 
```
zephyr.uf2 file created in build/zephyr
