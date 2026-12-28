[Home](../../README.md) · [Documentation](../README.md)

# i2c - Devices on the I2C bus

Lists what answers on the I2C bus, with the usual part at each address. The first check after
wiring a module such as the [real-time clock](../hardware/rtc-ds3231.md). Needs a board profile
with I2C pins (capability `I2C bus`). Source:
[`src/tools/i2c/i2c_tool.cpp`](../../src/tools/i2c/i2c_tool.cpp),
[`src/drivers/i2c.cpp`](../../src/drivers/i2c.cpp).

## Command `i2c`

On the reference build, with the PN532 NFC reader and the blue DS3231 module (its EEPROM answers at
0x57):

```
mantis> i2c
  Bus SDA 41, SCL 42
  0x24  PN532 NFC reader
  0x57  EEPROM (AT24Cxx)
  0x68  DS3231 real-time clock (or MPU-6050)
  3 devices
```

The bus runs at 100 kHz, safe with long wires. Several modules can share it: each has its own
address. Addresses the command recognises:

| Address | Usual part |
|---------|-----------|
| 0x24 | PN532 NFC reader |
| 0x3C, 0x3D | OLED display (SSD1306) |
| 0x40 | INA219 current sensor, HTU21D or SHT2x |
| 0x44, 0x45 | SHT3x temperature and humidity |
| 0x48 | ADS1115 converter, LM75 temperature |
| 0x50 - 0x57 | EEPROM (AT24Cxx) |
| 0x68 | DS3231 real-time clock (also MPU-6050) |
| 0x76, 0x77 | BME280 / BMP280 pressure sensor |

"No device answers": check SDA and SCL (not swapped), the 3.3 V supply and GND of the module.
