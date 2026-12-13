program halradio(output);
{ WiFi, network sockets and BLE: scan results by index, handles for sockets, events read from queues. }
const
{$include 'hal_const.inc'}
var
  i, n, found, rssi, chan, sec, slen, st, ev, srv, cli, conn, caddr, port, sent, got, ip, gw, mask, state, svc, ch: integer;
  ssid, pass, buf, mac: array [1..64] of char;
  pssid: packed array [1..7] of char;
  ppass: packed array [1..8] of char;
  phost: packed array [1..9] of char;
  host: array [1..9] of char;
  up, isp, c: boolean;
{$include 'hal_wifi.inc'}
{$include 'hal_net.inc'}
{$include 'hal_ble.inc'}
{$include 'hal_timer.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  { WiFi station: scan, connect to a simulated network and read the events }
  check(1, hal_wifi_init(hal_wifi_mode_sta));
  check(2, hal_wifi_scan(3000, found));
  writeln('networks found ', found > 0);
  check(3, hal_wifi_scan_get(0, ssid[1], 64, slen, rssi, chan, sec, mac[1]));
  writeln('first network has a name ', slen > 0, ', rssi negative ', rssi < 0);
  writeln('index past the end ', hal_wifi_scan_get(found, ssid[1], 64, slen, rssi, chan, sec, mac[1]): 1);
  ppass := 'password';
  unpack(ppass, pass, 1);
  writeln('security ', sec: 1);
  check(5, hal_wifi_connect(ssid[1], slen, pass[1], 8, 0, false, 0, 0, 0));
  hal_delay_ms(1500);
  check(6, hal_wifi_get_status(state, ip, gw, mask, rssi, buf[1], 64, slen));
  writeln('wifi state ', state: 1);
  n := 0;
  while hal_wifi_event_next(ev) do
  begin
    write('event ', ev: 1, ' ');
    n := n + 1
  end;
  writeln('events ', n: 1);
  check(7, hal_wifi_get_mac(mac[1]));
  check(8, hal_wifi_disconnect);
  check(9, hal_wifi_deinit);

  { TCP on the local host: a server socket and a client socket in the same program }
  phost := 'localhost';
  unpack(phost, host, 1);
  check(10, hal_net_resolve(host[1], 9, ip, 1000));
  writeln('localhost ', ip: 1);
  check(11, hal_net_socket_open(hal_net_tcp, srv));
  check(12, hal_net_bind(srv, 45871));
  check(13, hal_net_listen(srv, 1));
  check(14, hal_net_socket_open(hal_net_tcp, cli));
  check(15, hal_net_connect(cli, ip, 45871, 1000));
  check(16, hal_net_accept(srv, conn, caddr, 1000));
  buf[1] := 'p';
  buf[2] := 'i';
  buf[3] := 'n';
  buf[4] := 'g';
  check(17, hal_net_send(cli, buf[1], 4, sent, 1000));
  check(18, hal_net_recv(conn, buf[1], 16, got, 1000));
  writeln('server got ', got: 1, ' ', buf[1], buf[4]);
  check(19, hal_net_is_connected(cli, c));
  writeln('client connected ', c);
  check(20, hal_net_socket_close(conn));
  check(21, hal_net_socket_close(cli));
  check(22, hal_net_socket_close(srv));
  writeln('closed handle ', hal_net_socket_close(srv): 1);

  { BLE: a service with one characteristic, advertising and a scan }
  buf[1] := 'b';
  buf[2] := 'l';
  buf[3] := 'e';
  check(23, hal_ble_init(buf[1], 3));
  check(24, hal_ble_svc_begin(6144, svc));
  check(25, hal_ble_svc_char(10767, hal_ble_prop_read + hal_ble_prop_write + hal_ble_prop_notify, 20));
  check(26, hal_ble_svc_commit);
  ch := hal_ble_char_handle(svc, 0);
  writeln('characteristic handle ', ch > 0);
  writeln('missing characteristic ', hal_ble_char_handle(svc, 5): 1);
  check(27, hal_ble_start_advertising(buf[1], 3, 100, true, buf[1], 0));
  check(28, hal_ble_get_connected(up, mac[1], isp));
  writeln('connected ', up);
  check(29, hal_ble_stop_advertising);
  check(30, hal_ble_scan_start(300));
  hal_delay_ms(400);
  n := 0;
  while hal_ble_scan_next(rssi, mac[1], isp, buf[1], 31, slen) do n := n + 1;
  writeln('scan results ', n >= 0);
  n := 0;
  while hal_ble_event_next(ev) do n := n + 1;
  check(31, hal_ble_scan_stop);
  check(32, hal_ble_deinit);
  writeln('done')
end.
