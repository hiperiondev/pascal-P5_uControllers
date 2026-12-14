program haluart(output);
{ UART group on a loop-back port: bytes written come back, events and errors are polled. }
const
{$include 'hal_const.inc'}
  port = 1;
var
  out, inp: array [1..16] of char;
  txt: packed array [1..5] of char;
  i, n, c: integer;
  flags, ev: uint32;
{$include 'hal_uart.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  check(1, hal_uart_init(port, hal_pin_default, hal_pin_default, hal_pin_none, hal_pin_none, 115200, 8,
                         hal_uart_parity_none, hal_uart_stop_1, hal_uart_flow_none, 256, 256, false,
                         hal_pin_none, false));
  check(2, hal_uart_enable_events(port));
  txt := 'hello';
  unpack(txt, out, 1);
  check(3, hal_uart_write(port, out[1], 5, 100));
  check(4, hal_uart_tx_wait(port, 100));
  check(5, hal_uart_available(port, n));
  writeln('available ', n: 1);
  check(6, hal_uart_read(port, inp[1], 16, n, 100));
  write('read ', n: 1, ' ');
  for i := 1 to n do write(inp[i]);
  writeln;
  ev := hal_uart_events(port);
  writeln('events rx_ready ', (ev div hal_uart_evmask_rx_ready) mod 2: 1);
  writeln('events again ', hal_uart_events(port): 1);

  { single characters }
  check(7, hal_uart_putc(port, 65, 100));
  check(8, hal_uart_getc(port, c, 100));
  writeln('getc ', c: 1);

  { nothing is waiting: the read times out with no data }
  i := hal_uart_read(port, inp[1], 4, n, 10);
  writeln('empty read status ', i: 1, ' got ', n: 1);

  check(9, hal_uart_get_errors(port, flags));
  writeln('errors ', flags: 1);
  check(10, hal_uart_set_baud(port, 9600));
  check(11, hal_uart_rx_clear(port));
  check(12, hal_uart_send_break(port, 100));
  check(13, hal_uart_flush(port));

  { a port that does not exist, and a block that is too large for one call }
  writeln('bad port ', hal_uart_flush(9): 1);
  check(14, hal_uart_disable_events(port));
  check(15, hal_uart_deinit(port));
  writeln('done')
end.
