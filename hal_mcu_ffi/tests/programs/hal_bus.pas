program halbus(output);
{ SPI and I2C groups: a device handle, loop-back transfers, the temperature sensor of the simulated I2C bus. }
const
{$include 'hal_const.inc'}
var
  tx, rx: array [1..8] of char;
  found: array [1..120] of char;
  i, n, h, a, b: integer;
{$include 'hal_spi.inc'}
{$include 'hal_i2c.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  { SPI: a device on bus 0 with no virtual chip answers with what it was sent (loop-back) }
  check(1, hal_spi_bus_init(0, hal_pin_default, hal_pin_default, hal_pin_default));
  check(2, hal_spi_dev_init(0, 10, 1000000, 0, true, hal_spi_bit_order_msb, 255, 100, h));
  writeln('handle ', h: 1);
  for i := 1 to 8 do tx[i] := chr(64 + i);
  check(3, hal_spi_transfer(h, tx[1], rx[1], 8));
  write('spi rx ');
  for i := 1 to 8 do write(rx[i]);
  writeln;
  check(4, hal_spi_select(h));
  check(5, hal_spi_write(h, tx[1], 4));
  check(6, hal_spi_read(h, rx[1], 4));
  check(7, hal_spi_deselect(h));
  check(8, hal_spi_transfer_async(h, tx[1], 8));
  i := 0;
  while hal_spi_async_status(h) = hal_err_busy do i := i + 1;
  writeln('async status ', hal_spi_async_status(h): 1);
  check(9, hal_spi_async_fetch(h, rx[1], 8));
  write('async rx ');
  for i := 1 to 8 do write(rx[i]);
  writeln;
  writeln('fetch twice ', hal_spi_async_fetch(h, rx[1], 8): 1);
  check(10, hal_spi_dev_deinit(h));
  writeln('bad handle ', hal_spi_select(h): 1);
  check(11, hal_spi_bus_deinit(0));

  { I2C: scan the bus and read the temperature register of the sensor at 0x48 }
  check(12, hal_i2c_init(0, hal_pin_default, hal_pin_default, 100000, true));
  check(13, hal_i2c_scan(0, found[1], 120, n, 10));
  write('devices ', n: 1, ':');
  for i := 1 to n do write(' ', ord(found[i]): 1);
  writeln;
  check(14, hal_i2c_probe(0, 72, 10));
  writeln('probe 0x20 ', hal_i2c_probe(0, 32, 10): 1);
  check(15, hal_i2c_read_reg(0, 72, 0, rx[1], 2, 10));
  a := ord(rx[1]);
  b := ord(rx[2]);
  writeln('temperature register ', a: 1, ' ', b: 1);
  tx[1] := chr(1);
  check(16, hal_i2c_write_read(0, 72, tx[1], 1, rx[1], 1, 10));
  writeln('config register ', ord(rx[1]): 1);
  check(17, hal_i2c_recover(0));
  check(18, hal_i2c_deinit(0));
  writeln('done')
end.
