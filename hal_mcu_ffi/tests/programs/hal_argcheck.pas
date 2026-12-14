program halargcheck(output);
{ An integer argument that does not fit the byte or the 16-bit parameter of the HAL is rejected with
  hal_err_invalid_arg; it is not wrapped to another port, address or channel. }
var
  v: uint32;
  h: integer;
{$include 'hal_dac.inc'}
{$include 'hal_i2c.inc'}
{$include 'hal_gpio.inc'}
{$include 'hal_rtc.inc'}
{$include 'hal_pwm.inc'}
{$include 'hal_sys.inc'}

begin
  writeln(hal_dac_write(256, 1));
  writeln(hal_dac_write(-1, 1));
  writeln(hal_dac_deinit(512));
  writeln(hal_i2c_probe(256, 80, 10));
  writeln(hal_i2c_probe(0, 256, 10));
  writeln(hal_i2c_probe(-1, 80, 10));
  writeln(hal_gpio_read_port(256, v));
  writeln(hal_gpio_write_port(300, 1, 1));
  { a date or time field that does not fit its type, a resolution of more than 8 bits, a value that is no enumerator }
  writeln(hal_rtc_set(2026, 12, 14, 266, 30, 0, 1));
  writeln(hal_rtc_set(65536 + 2026, 12, 14, 10, 30, 0, 1));
  writeln(hal_rtc_set_alarm(2026, 12, 14, 10, 30, -1, 1));
  writeln(hal_pwm_init(0, 1000, 264, h));
  writeln(hal_gpio_config(0, 9, 0, 0, 0, false));
  writeln(hal_gpio_attach_irq(0, 77));
  writeln(hal_system_sleep(9))
end.
