program constexpr(output);
{ constants and the bounds of subranges are constant expressions }
const
  n = 10;
  m = n - 1;
  k = (n + 2) * 3 - m div 2;
  r = n / 4;
  neg = -n;
  big = 4000000000;
  sum = big + 294967295;
  flag = (n > 5) and not (m < 3);
  ch = chr(ord('a') + 2);
  next = succ(n) * pred(n);
  abs1 = abs(neg) + sqr(3) + ord(odd(n + 1));
  trunc1 = trunc(r * 10.0) + round(2.5);
type
  idx = 0..n - 1;
  idx2 = m..n * 2;
  idx3 = neg + 2..-1;
  letters = 'a'..chr(ord('a') + 4);
  arr = array [0..n - 1] of integer;
  wide = array [m..m + 1, 1..2 * 2] of char;
var
  a: arr;
  w: wide;
  i: idx;
  j: idx2;
  l: letters;
begin
  for i := 0 to n - 1 do a[i] := i * k;
  writeln(m, k, r:6:2, neg, flag);
  writeln(ch, a[9], next, abs1, trunc1);
  writeln(big, sum);
  j := n * 2;
  l := 'e';
  w[m, 4] := 'x';
  writeln(j, l, w[9, 4], neg + 2)
end.
