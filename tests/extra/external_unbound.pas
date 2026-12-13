program external_unbound(output);
{ A routine that no host module provides stops the program before it runs. }
{$x+}
procedure missing(n: integer); external 'nowhere';
begin
  writeln('started');
  missing(1)
end.
