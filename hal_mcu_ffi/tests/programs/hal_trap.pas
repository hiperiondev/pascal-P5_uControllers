program haltrap(output);
{ A block larger than one call moves is a Pascal run-time error, not a silent truncation. }
var
  buf: array [1..8] of char;
  n: integer;
{$include 'hal_rng.inc'}
begin
  writeln('before');
  n := hal_rng_get(buf[1], 5000);
  writeln('not reached')
end.
