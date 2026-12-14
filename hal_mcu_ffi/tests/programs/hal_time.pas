program haltime(output);
{ Time, timers, interrupts, watchdog, RTC, random numbers and the system group. }
const
{$include 'hal_const.inc'}
var
  h, i, src, y, mo, d, hh, mi, s, wd, cores, len, cause: integer;
  hi, lo, hi2, lo2, t, n, state, mn, mx, v, flash, ram: uint32;
  rnd: array [1..16] of char;
  uid: array [1..16] of char;
  ok: boolean;
{$include 'hal_timer.inc'}
{$include 'hal_irq.inc'}
{$include 'hal_wdt.inc'}
{$include 'hal_rtc.inc'}
{$include 'hal_rng.inc'}
{$include 'hal_sys.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  { time base and delays }
  hal_time_us(hi, lo);
  hal_delay_ms(20);
  hal_time_us(hi2, lo2);
  writeln('time advanced ', (hi2 > hi) or ((hi2 = hi) and (lo2 - lo >= 20000)));
  t := hal_millis;
  hal_delay_us(500);
  writeln('millis ', hal_millis - t >= 0);

  { a periodic timer is polled: it fires about every 5 ms }
  check(1, hal_timer_create(h));
  check(2, hal_timer_start(h, hal_timer_periodic, 5000));
  hal_delay_ms(60);
  check(3, hal_timer_stop(h));
  n := hal_timer_fired(h);
  writeln('timer fired several times ', (n >= 4) and (n <= 14));
  writeln('fired is taken ', hal_timer_fired(h): 1);
  check(4, hal_timer_start(h, hal_timer_oneshot, 2000));
  hal_delay_ms(20);
  writeln('one shot ', hal_timer_fired(h): 1);
  check(5, hal_timer_destroy(h));

  { interrupts: the critical section and the counter of a vector }
  state := hal_irq_save;
  writeln('in isr ', hal_in_isr);
  hal_irq_restore(state);
  check(6, hal_irq_attach(1));
  check(7, hal_irq_enable(1));
  check(8, hal_irq_set_priority(1, 2));
  writeln('irq count ', hal_irq_count(1): 1);
  check(9, hal_irq_disable(1));
  check(10, hal_irq_clear_pending(1));
  check(11, hal_irq_detach(1));

  { watchdog }
  check(12, hal_wdt_get_limits(mn, mx));
  writeln('limits ', (mn > 0) and (mx > mn));
  check(13, hal_wdt_set_early_warning(500));
  check(14, hal_wdt_init(2000, 0, false, false));
  check(15, hal_wdt_feed);
  writeln('warning ', hal_wdt_warning: 1);
  check(17, hal_wdt_stop);

  { RTC }
  check(18, hal_rtc_init);
  check(19, hal_rtc_set(2030, 6, 15, 12, 30, 45, 0));
  check(20, hal_rtc_get(y, mo, d, hh, mi, s, wd));
  writeln('date ', y: 1, '-', mo: 1, '-', d: 1, ' ', hh: 1, ':', mi: 1, ' weekday ', wd: 1);
  check(21, hal_rtc_is_valid(ok));
  writeln('valid ', ok);
  check(22, hal_rtc_set_alarm_in(1));
  hal_delay_ms(1300);
  writeln('alarm ', hal_rtc_alarm_fired: 1);
  check(23, hal_rtc_cancel_alarm);
  check(24, hal_rtc_get_unix(hi, lo));
  writeln('unix high word ', hi: 1);

  { random numbers }
  check(25, hal_rng_get(rnd[1], 16));
  check(26, hal_rng_u32(v));

  { system }
  check(27, hal_init);
  check(28, hal_system_get_reset_cause(cause));
  writeln('reset cause ', cause: 1);
  len := 16;
  check(29, hal_system_get_uid(uid[1], len));
  writeln('uid length ', len > 0);
  check(30, hal_system_get_info(flash, ram, cores));
  writeln('chip ', (flash <> 0) and (ram <> 0) and (cores >= 1));
  writeln('cpu ', hal_system_cpu_freq_hz <> 0);
  writeln('core ', hal_core_id: 1);
  check(31, hal_system_retained_set(3, 12345));
  check(32, hal_system_retained_get(3, v));
  writeln('retained ', v: 1);
  check(33, hal_sleep_wakeup_timer(5));
  check(34, hal_system_sleep(hal_sleep_idle));
  check(35, hal_system_get_wake_source(src));
  writeln('done')
end.
