program case_default(output);
{ the default clause of a case statement: `otherwise` or `default`, with or without a colon; the words are not
  reserved, so a constant of that name is a label of the case }
const
  limit = 3;
type
  color = (red, green, blue, black);
var
  i: integer;
  c: color;
  ch: char;
  hits: integer;

procedure describe(n: integer);
begin
  case n of
    0: write('zero');
    1, 2: write('low');
    limit: write('limit');
    otherwise write('high')
  end
end;

begin
  for i := -1 to 5 do
  begin
    write(i: 2, ' ');
    describe(i);
    writeln
  end;
  for c := red to black do
    case c of
      red: writeln('red');
      green: writeln('green');
      default: writeln('not red or green')
    end;
  for ch := 'a' to 'e' do
    case ch of
      'a', 'e': write('vowel ');
      default:
        begin
          write('consonant');
          write(' ')
        end
    end;
  writeln;
  hits := 0;
  for i := 1 to 4 do
    case i of
      2: hits := hits + 10;
      otherwise;
    end;
  writeln(hits);
  case hits of
    otherwise writeln('only the default clause')
  end;
  case hits * 2 of
    1: writeln('odd')
  end;
  writeln('not reached')
end.
