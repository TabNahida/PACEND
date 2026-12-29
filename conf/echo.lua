ngx.req.read_body()
ngx.header['Content-Type'] = 'application/octet-stream'
ngx.print(ngx.req.get_body_data() or '')
