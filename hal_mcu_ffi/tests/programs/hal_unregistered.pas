program halunregistered(output);
{ A group that the runner was built without: the call stops the program with an external routine error. }
var
  b: boolean;
  n: integer;
{$include 'hal_wifi.inc'}
begin
  writeln('before');
  n := hal_wifi_init(0);
  writeln('not reached')
end.
