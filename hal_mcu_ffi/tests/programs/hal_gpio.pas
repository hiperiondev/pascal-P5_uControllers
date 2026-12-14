program halgpio(output);
{ GPIO group: configuration, levels, ports and interrupt counting through the HAL, whatever the port. }
const
{$include 'hal_const.inc'}
  pin_out = 3;
  pin_in = 4;
var
  st, level, n: integer;
  value: uint32;
  b: boolean;
{$include 'hal_gpio.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  writeln('valid ', hal_gpio_is_valid(pin_out));
  check(1, hal_gpio_config(pin_out, hal_gpio_output, hal_gpio_pull_none, hal_gpio_speed_default,
                           hal_gpio_drive_default, false));
  check(2, hal_gpio_write(pin_out, true));
  check(3, hal_gpio_read(pin_out, b));
  writeln('level ', b);
  check(4, hal_gpio_toggle(pin_out));
  check(5, hal_gpio_read(pin_out, b));
  writeln('toggled ', b);

  { interrupts: count the edges of a pin }
  check(6, hal_gpio_config(pin_in, hal_gpio_input, hal_gpio_pull_up, hal_gpio_speed_default,
                           hal_gpio_drive_default, false));
  check(7, hal_gpio_attach_irq(pin_in, hal_gpio_irq_any));
  writeln('count ', hal_gpio_irq_count(pin_in): 1);
  check(8, hal_gpio_detach_irq(pin_in));

  { port access: pins 0 to 7 as outputs }
  for n := 0 to 7 do
    check(20 + n, hal_gpio_config(n, hal_gpio_output, hal_gpio_pull_none, hal_gpio_speed_default,
                                  hal_gpio_drive_default, false));
  check(9, hal_gpio_write_port(0, 255, 165));
  check(10, hal_gpio_read_port(0, value));
  writeln('port ', value: 1);

  { a pin that does not exist }
  st := hal_gpio_write(hal_pin_none, true);
  writeln('bad pin ', st: 1);
  writeln('done')
end.
