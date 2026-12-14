program halargcheck(output);
{ An integer argument that does not fit the byte or the 16-bit parameter of the HAL is rejected with
  hal_err_invalid_arg; it is not wrapped to another port, address or channel. }
var
  v: uint32;
{$include 'hal_dac.inc'}
{$include 'hal_i2c.inc'}
{$include 'hal_gpio.inc'}

begin
  writeln(hal_dac_write(256, 1));
  writeln(hal_dac_write(-1, 1));
  writeln(hal_dac_deinit(512));
  writeln(hal_i2c_probe(256, 80, 10));
  writeln(hal_i2c_probe(0, 256, 10));
  writeln(hal_i2c_probe(-1, 80, 10));
  writeln(hal_gpio_read_port(256, v));
  writeln(hal_gpio_write_port(300, 1, 1))
end.
