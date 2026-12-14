program halbits(output);
{ Bit operations of the HAL (module hal_sys): and, or, xor, not, shifts, rotations, single bits, bit fields and the
  population count, on words of 32 bits that Pascal sees as `uint32`. }
var
  vals: array [1..6] of uint32;
  counts: array [1..8] of uint32;
  pos, width: array [1..8] of integer;
  i, j: integer;
  v, n: uint32;
{$include 'hal_sys.inc'}

begin
  vals[1] := 0;
  vals[2] := 1;
  vals[3] := 4294967295;
  vals[4] := 305419896;
  vals[5] := 2147483649;
  vals[6] := 1431655765;
  counts[1] := 0;
  counts[2] := 1;
  counts[3] := 4;
  counts[4] := 31;
  counts[5] := 32;
  counts[6] := 33;
  counts[7] := 4294967295;
  counts[8] := 100;
  pos[1] := 0;  width[1] := 8;
  pos[2] := 4;  width[2] := 4;
  pos[3] := 28; width[3] := 4;
  pos[4] := 28; width[4] := 8;
  pos[5] := 31; width[5] := 1;
  pos[6] := 0;  width[6] := 32;
  pos[7] := 5;  width[7] := 0;
  pos[8] := 32; width[8] := 4;

  for i := 1 to 6 do
  begin
    v := vals[i];
    writeln('v ', v: 1, ' not ', hal_bit_not(v): 1, ' count ', hal_bit_count(v): 1);
    for j := 1 to 8 do
    begin
      n := counts[j];
      writeln('  n ', n: 1, ' shl ', hal_bit_shl(v, n): 1, ' shr ', hal_bit_shr(v, n): 1, ' sar ',
              hal_bit_sar(v, n): 1, ' rol ', hal_bit_rol(v, n): 1, ' ror ', hal_bit_ror(v, n): 1);
      writeln('  bit ', n: 1, ' test ', hal_bit_test(v, n), ' set ', hal_bit_set(v, n): 1, ' clear ',
              hal_bit_clear(v, n): 1, ' toggle ', hal_bit_toggle(v, n): 1);
      writeln('  field ', pos[j]: 1, ' ', width[j]: 1, ' extract ', hal_bit_extract(v, pos[j], width[j]): 1,
              ' insert ', hal_bit_insert(v, 165, pos[j], width[j]): 1, ' ', hal_bit_insert(v, 4294967295, pos[j], width[j]): 1)
    end
  end;

  for i := 1 to 6 do
    for j := 1 to 6 do
      writeln('and ', hal_bit_and(vals[i], vals[j]): 1, ' or ', hal_bit_or(vals[i], vals[j]): 1, ' xor ',
              hal_bit_xor(vals[i], vals[j]): 1)
end.
