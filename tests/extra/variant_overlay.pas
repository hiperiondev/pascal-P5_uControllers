program v1(output);
type ty = (ints, reals, bools, chars, notyp);
var s: array [1..5] of record case ty of ints: (i: integer); reals: (r: real); bools: (b: boolean); chars: (c: char); notyp: () end;
    t: integer;
begin
  t := 1; s[t].i := 65; s[t+1] := s[t]; writeln(s[t+1].c);
  s[3].c := 'x'; writeln(s[3].c, ord(s[3].c));
  s[4].i := 66; s[4].c := succ(s[4].c); writeln(s[4].c)
end.
