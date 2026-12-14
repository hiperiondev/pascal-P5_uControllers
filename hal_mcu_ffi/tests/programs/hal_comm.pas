program halcomm(output);
{ CAN, I2S, USB CDC and Bluetooth serial. }
const
{$include 'hal_const.inc'}
var
  flags, dlc, state, i, n, written: integer;
  id, txe, rxe, pending: uint32;
  data, back: array [1..64] of char;
  c: boolean;
  samples: array [1..16] of char;
{$include 'hal_can.inc'}
{$include 'hal_i2s.inc'}
{$include 'hal_usb_cdc.inc'}
{$include 'hal_bt.inc'}
{$include 'hal_timer.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  { CAN: a frame sent in loop-back mode is received by the same controller }
  check(1, hal_can_init(0, hal_pin_default, hal_pin_default, 500000, 0, hal_can_mode_loopback));
  check(2, hal_can_enable_rx_count(0));
  for i := 1 to 4 do data[i] := chr(16 * i);
  check(3, hal_can_send(0, 291, 0, data[1], 4, 100));
  check(4, hal_can_receive(0, id, flags, dlc, back[1], 8, 100));
  writeln('frame id ', id: 1, ' flags ', flags: 1, ' dlc ', dlc: 1, ' data ', ord(back[1]): 1, ' ', ord(back[4]): 1);
  writeln('rx count ', hal_can_rx_count(0): 1);
  check(5, hal_can_send(0, 536870911, hal_can_flag_extended, data[1], 2, 100));
  check(6, hal_can_add_filter(0, 256, 2047, false));
  check(7, hal_can_get_status(0, state, txe, rxe, pending));
  writeln('state ', state: 1, ' pending ', pending: 1);
  check(8, hal_can_clear_filters(0));
  check(9, hal_can_disable_rx_count(0));
  check(10, hal_can_deinit(0));

  { I2S transmitter: 8 bytes of samples }
  check(11, hal_i2s_init(0, hal_i2s_dir_tx, false, hal_i2s_fmt_philips, 16000, 16, 2, hal_pin_default,
                         hal_pin_default, hal_pin_default, hal_pin_none, false, hal_pin_none));
  for i := 1 to 16 do samples[i] := chr(i);
  check(12, hal_i2s_write(0, samples[1], 16, written, 1000));
  writeln('i2s written ', written: 1);
  check(13, hal_i2s_deinit(0));

  { USB CDC on a loop-back device }
  check(14, hal_usb_cdc_init);
  check(15, hal_usb_cdc_connected(c));
  writeln('cdc connected ', c);
  check(16, hal_usb_cdc_write(data[1], 4, 100));
  check(17, hal_usb_cdc_available(n));
  writeln('cdc available ', n: 1);
  check(18, hal_usb_cdc_read(back[1], 8, n, 100));
  writeln('cdc read ', n: 1, ' ', ord(back[2]): 1);
  check(19, hal_usb_cdc_deinit);

  { Bluetooth serial: the simulated paired host echoes }
  data[1] := 'o';
  data[2] := 'k';
  check(20, hal_bt_spp_init(data[1], 2));
  c := false;
  i := 0;
  while (not c) and (i < 40) do
  begin
    hal_delay_ms(50);
    check(21, hal_bt_spp_connected(c));
    i := i + 1
  end;
  writeln('spp connected ', c);
  check(22, hal_bt_spp_write(data[1], 2, 100));
  hal_delay_ms(50);
  check(23, hal_bt_spp_available(n));
  check(24, hal_bt_spp_read(back[1], 8, n, 100));
  writeln('spp echo ', n: 1, ' ', back[1], back[2]);
  check(25, hal_bt_spp_deinit);
  writeln('done')
end.
