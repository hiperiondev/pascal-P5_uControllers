program guess(output);
{ Guess the number: an interactive console game that runs on the dummy port of the HAL.

  The program is plain ISO 7185 Pascal plus the `external` routines of hal_mcu_ffi, and it uses only the HAL:
    - UART 0 is the console. The dummy port wires it to the standard input and output of the process.
    - the RNG chooses the secret number,
    - the millisecond clock times a round,
    - GPIO pin 2 is a LED that lights up when a guess is warm (the dummy port can trace it),
    - the NVM keeps the best score (fewest tries) between runs.

  ISO 7185 has no strings of variable length and the HAL takes a block of characters, so a message is a
  packed array of 32 characters: a shorter text is padded with blanks (they are not sent) and a longer one is
  written as several calls. }
const
{$include 'hal_const.inc'}
  uart_port = 0;
  led_pin = 2;
  low_limit = 1;
  high_limit = 100;
  max_tries = 7;
  warm_range = 5;
  input_timeout_ms = 60000;
  output_timeout_ms = 1000;
  line_max = 16;
type
  msg = packed array [1..32] of char;
var
  obuf: array [1..32] of char;
  ibuf: array [1..16] of char;
  ns, key: array [1..8] of char;
  pns: packed array [1..4] of char;
  pkey: packed array [1..4] of char;
  ilen, value, secret, tries, best, started, st: integer;
  got_line, num_ok, quit, playing, won, warm: boolean;
{$include 'hal_uart.inc'}
{$include 'hal_gpio.inc'}
{$include 'hal_timer.inc'}
{$include 'hal_rng.inc'}
{$include 'hal_nvm.inc'}

{ Sends the first n characters of obuf to the console. }
procedure send(n: integer);
begin
  st := hal_uart_write(uart_port, obuf[1], n, output_timeout_ms)
end;

procedure put_ch(c: char);
begin
  obuf[1] := c;
  send(1)
end;

procedure put_nl;
begin
  put_ch(chr(10))
end;

{ Sends a message without its trailing blanks. }
procedure puts(s: msg);
var
  n, i: integer;
begin
  n := 32;
  while (n > 0) and (s[n] = ' ') do
    n := n - 1;
  for i := 1 to n do
    obuf[i] := s[i];
  if n > 0 then
    send(n)
end;

procedure put_int(v: integer);
var
  d: array [1..11] of char;
  n, i: integer;
begin
  if v = 0 then
    put_ch('0')
  else
  begin
    if v < 0 then
    begin
      put_ch('-');
      v := -v
    end;
    n := 0;
    while v > 0 do
    begin
      n := n + 1;
      d[n] := chr(ord('0') + v mod 10);
      v := v div 10
    end;
    for i := n downto 1 do
      put_ch(d[i])
  end
end;

{ Reads one line from the console into ibuf (lower case, without the line end). got_line is false when no
  character arrives for input_timeout_ms or the UART fails. }
procedure get_line;
var
  c: integer;
  done: boolean;
begin
  ilen := 0;
  got_line := false;
  done := false;
  while not done do
  begin
    st := hal_uart_getc(uart_port, c, input_timeout_ms);
    if st <> hal_ok then
      done := true
    else if c = 10 then
    begin
      got_line := true;
      done := true
    end
    else if c <> 13 then
    begin
      if (c >= ord('A')) and (c <= ord('Z')) then
        c := c + (ord('a') - ord('A'));
      if ilen < line_max then
      begin
        ilen := ilen + 1;
        ibuf[ilen] := chr(c)
      end
    end
  end
end;

{ Reads ibuf as a decimal number: value, and num_ok false if the line is empty or has another character. }
procedure parse_number;
var
  i: integer;
begin
  num_ok := ilen > 0;
  value := 0;
  for i := 1 to ilen do
    if (ibuf[i] >= '0') and (ibuf[i] <= '9') then
    begin
      if value < 100000 then
        value := value * 10 + (ord(ibuf[i]) - ord('0'))
    end
    else
      num_ok := false
end;

procedure led(on: boolean);
begin
  st := hal_gpio_write(led_pin, on)
end;

{ A random number from low_limit to high_limit. }
function pick: integer;
var
  v: integer;
begin
  if hal_rng_u32(v) <> hal_ok then
    v := hal_millis;
  if v < 0 then
    v := -(v + 1);
  pick := v mod (high_limit - low_limit + 1) + low_limit
end;

procedure load_best;
begin
  best := 0;
  if hal_nvm_init = hal_ok then
    if hal_nvm_get_i32(ns[1], 4, key[1], 4, best) <> hal_ok then
      best := 0
end;

procedure save_best;
begin
  st := hal_nvm_set_i32(ns[1], 4, key[1], 4, best);
  st := hal_nvm_commit
end;

procedure play_round;
var
  i: integer;
begin
  secret := pick;
  tries := 0;
  won := false;
  quit := false;
  led(false);
  started := hal_millis;
  puts('I picked a number from 1 to 100.'); put_nl;
  puts('You have 7 tries. Type q to quit'); put_nl;
  while (tries < max_tries) and (not won) and (not quit) do
  begin
    puts('Try                             '); put_ch(' '); put_int(tries + 1); put_ch('/'); put_int(max_tries);
    puts('>                               '); put_ch(' ');
    get_line;
    if not got_line then
    begin
      put_nl;
      puts('No input for a minute. Bye.     '); put_nl;
      quit := true
    end
    else if (ilen = 1) and (ibuf[1] = 'q') then
      quit := true
    else
    begin
      parse_number;
      if not num_ok then
      begin
        puts('Type a number or q to quit.     '); put_nl
      end
      else if (value < low_limit) or (value > high_limit) then
      begin
        puts('Out of range: use 1 to 100.     '); put_nl
      end
      else
      begin
        tries := tries + 1;
        if value = secret then
          won := true
        else
        begin
          if value < secret then
            puts('Too low.                        ')
          else
            puts('Too high.                       ');
          warm := abs(value - secret) <= warm_range;
          led(warm);
          if warm then
            puts(' Warm! The LED is on.           ');
          put_nl
        end
      end
    end
  end;
  if won then
  begin
    puts('Correct! It was                 '); put_ch(' '); put_int(secret); put_ch('.'); put_nl;
    puts('Tries:                          '); put_ch(' '); put_int(tries);
    puts('  Time:                         '); put_ch(' '); put_int((hal_millis - started) div 1000);
    puts(' s                              '); put_nl;
    for i := 1 to 6 do
    begin
      st := hal_gpio_toggle(led_pin);
      hal_delay_ms(80)
    end;
    led(false);
    if (best = 0) or (tries < best) then
    begin
      best := tries;
      save_best;
      puts('New best score!                 '); put_nl
    end
    else
    begin
      puts('Best score:                     '); put_ch(' '); put_int(best); put_nl
    end
  end
  else if not quit then
  begin
    puts('Out of tries. It was            '); put_ch(' '); put_int(secret); put_ch('.'); put_nl
  end
end;

begin
  st := hal_uart_init(uart_port, hal_pin_default, hal_pin_default, hal_pin_none, hal_pin_none, 115200, 8,
                      hal_uart_parity_none, hal_uart_stop_1, hal_uart_flow_none, 256, 256, false,
                      hal_pin_none, false);
  if st <> hal_ok then
    writeln('UART init failed, status ', st: 1)
  else
  begin
    pns := 'game';
    pkey := 'best';
    unpack(pns, ns, 1);
    unpack(pkey, key, 1);
    st := hal_gpio_config(led_pin, hal_gpio_output, hal_gpio_pull_none, hal_gpio_speed_default,
                          hal_gpio_drive_default, false);
    load_best;
    puts('=== Guess the number (HAL demo) '); put_nl;
    if best > 0 then
    begin
      puts('Best score so far:              '); put_ch(' '); put_int(best); put_nl
    end;
    playing := true;
    while playing do
    begin
      play_round;
      if quit then
        playing := false
      else
      begin
        puts('Play again? (y/n)               '); put_ch(' ');
        get_line;
        playing := got_line and (ilen > 0) and (ibuf[1] = 'y')
      end
    end;
    puts('Bye.                            '); put_nl;
    st := hal_uart_tx_wait(uart_port, output_timeout_ms);
    led(false);
    st := hal_uart_deinit(uart_port)
  end
end.
