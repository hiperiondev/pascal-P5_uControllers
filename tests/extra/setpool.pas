program setpool(output);
{ A set that waits on the evaluation stack must survive calls that build many sets of their own. }
type
  small = set of 0..40;
var
  r: small;
  i, total: integer;

procedure show(s: small);
var e: integer;
begin
  for e := 0 to 40 do
    if e in s then write(e: 3);
  writeln
end;

{ builds hundreds of temporary sets and returns n unchanged }
function churn(n: integer): integer;
var k: integer; t: small;
begin
  t := [];
  for k := 1 to 300 do
    t := t + [k mod 20] - [(k + 3) mod 20] * [k mod 7];
  churn := n + ord(t = [41])
end;

{ the constructor of every activation is still waiting while the recursive call runs }
function nest(n: integer): integer;
var s: small;
begin
  if n = 0 then nest := 0
  else begin
    s := [n, nest(n - 1) mod 30 + 1, churn(2)];
    nest := ord(n in s) + ord(2 in s) + ord(churn(40) in s) + n
  end
end;

begin
  r := [1, 2, churn(5), 7];
  show(r);
  r := [1, 2] + [churn(5)] + [9];
  show(r);
  r := [3] * [churn(2), churn(3)] + [churn(10)];
  show(r);
  if [3] <= [3, churn(4)] then writeln('subset') else writeln('not a subset');
  if churn(6) in [1, churn(5), 40] then writeln('member') else writeln('not a member');
  total := nest(25);
  writeln(total)
end.
