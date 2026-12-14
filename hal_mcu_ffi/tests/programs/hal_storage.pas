program halstorage(output);
{ NVM, flash, DMA, CRC helpers and status texts. }
const
{$include 'hal_const.inc'}
var
  ns, key, key2, data, back: array [1..16] of char;
  pns, pkey, pkey2, pdata: packed array [1..8] of char;
  n, i, len, iv: integer;
  size, esize, wsize, ev, v: uint32;
  ro: boolean;
  src, dst: array [1..32] of char;
  msg: array [1..9] of char;
  pmsg: packed array [1..9] of char;
  text: array [1..20] of char;
{$include 'hal_nvm.inc'}
{$include 'hal_flash.inc'}
{$include 'hal_dma.inc'}
{$include 'hal_sys.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  pns := 'settings';
  pkey := 'counter ';
  pkey2 := 'name    ';
  pdata := 'raw data';
  unpack(pns, ns, 1);
  unpack(pkey, key, 1);
  unpack(pkey2, key2, 1);
  unpack(pdata, data, 1);

  { NVM }
  check(1, hal_nvm_init);
  check(2, hal_nvm_erase_all(ns[1], 8));
  check(3, hal_nvm_set_u32(ns[1], 8, key[1], 7, 4294967295));
  check(4, hal_nvm_get_u32(ns[1], 8, key[1], 7, v));
  writeln('u32 ', v: 1);
  check(5, hal_nvm_set_i32(ns[1], 8, key[1], 7, -42));
  check(6, hal_nvm_get_i32(ns[1], 8, key[1], 7, iv));
  writeln('i32 ', iv: 1);
  check(7, hal_nvm_set_blob(ns[1], 8, key2[1], 4, data[1], 8));
  len := 16;
  check(8, hal_nvm_get_blob(ns[1], 8, key2[1], 4, back[1], len));
  write('blob ', len: 1, ' ');
  for i := 1 to len do write(back[i]);
  writeln;
  check(9, hal_nvm_set_str(ns[1], 8, key2[1], 4, data[1], 8));
  check(10, hal_nvm_get_str(ns[1], 8, key2[1], 4, back[1], 16, n));
  write('string ', n: 1, ' ');
  for i := 1 to n do write(back[i]);
  writeln;
  check(11, hal_nvm_commit);
  check(12, hal_nvm_erase(ns[1], 8, key[1], 7));
  writeln('erased key ', hal_nvm_get_u32(ns[1], 8, key[1], 7, v): 1);

  { flash: region 0 is the data zone }
  check(13, hal_flash_get_info(0, size, esize, wsize, ev, ro));
  writeln('region 0 erase unit ', esize: 1, ' write unit ', wsize: 1, ' erased value ', ev: 1, ' read only ', ro);
  writeln('region 2 read only ', hal_flash_get_info(2, size, esize, wsize, ev, ro): 1, ' ', ro);
  check(14, hal_flash_erase(0, 0, esize));
  check(15, hal_flash_write(0, 0, data[1], 8));
  check(16, hal_flash_read(0, 0, back[1], 8));
  write('flash ');
  for i := 1 to 8 do write(back[i]);
  writeln;
  writeln('write protected ', hal_flash_write(2, 0, data[1], 8): 1);

  { DMA }
  for i := 1 to 32 do src[i] := chr(i + 64);
  check(17, hal_dma_memcpy(dst[1], src[1], 32, 100));
  writeln('dma copy ', dst[1], dst[32]);
  check(18, hal_dma_memcpy_async(src[1], 16));
  while hal_dma_async_status = hal_err_busy do ;
  check(19, hal_dma_async_fetch(dst[1], 16));
  writeln('async copy ', dst[1], dst[16]);

  { CRC and status texts }
  pmsg := '123456789';
  unpack(pmsg, msg, 1);
  writeln('crc32 ', hal_crc32_update(0, msg[1], 9): 1);
  writeln('crc16 ccitt ', hal_crc16_ccitt_update(65535, msg[1], 9): 1);
  writeln('crc16 modbus ', hal_crc16_modbus_update(65535, msg[1], 9): 1);
  writeln('crc8 maxim ', hal_crc8_maxim_update(0, msg[1], 9): 1);
  n := hal_status_str(hal_err_timeout, text[1], 20);
  write('status ');
  for i := 1 to n do write(text[i]);
  writeln;
  writeln('done')
end.
